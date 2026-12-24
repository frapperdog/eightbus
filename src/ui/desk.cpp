#include "ui/desk.hpp"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QProcess>
#include <QSettings>
#include <QUrl>
#include <algorithm>
#include <cmath>

#include "dsp/processors.hpp"
#include "protocol/paths.hpp"

namespace eightbus {
namespace {
constexpr double kSilence = -100;
constexpr double kFallPerUpdate = 20.0 / 30;  // 20 dB per second at 30 updates a second

QString toName(QString key) { return key.replace('.', '_'); }

template <std::size_t N>
void follow(std::array<double, N>& shown, const QJsonArray& now) {
    for (std::size_t i = 0; i < N; ++i) shown[i] = std::max(now.at(static_cast<int>(i)).toDouble(kSilence), shown[i] - kFallPerUpdate);
}
}  // namespace

Desk::Desk(QObject* parent) : QObject(parent) {
    for (const Param& p : params())
        values_.insert(toName(QString::fromStdString(p.key)), p.type == ParamType::Switch ? QVariant(p.def != 0)
                       : p.type == ParamType::Choice ? QVariant(QString::fromLatin1(p.choices[static_cast<std::size_t>(p.def)].data())) : QVariant(p.def));
    for (int s = 0; s < kStrips; ++s) {
        const QString base = "strip_" + QString::fromLatin1(kStripNames[s].data());
        values_.insert(base + "_label", QString());
        if (s < kPhysicalStrips) values_.insert(base + "_device", QString());
    }
    for (int b = 0; b < kHardwareBuses; ++b) values_.insert("bus_" + QString::fromLatin1(kBusNames[b].data()) + "_device", QString());
    for (int n = 1; n <= kNetworkStreams; ++n)
        for (const char* name : {"net_in_%1_name", "net_in_%1_from", "net_out_%1_name", "net_out_%1_to"}) values_.insert(QString(name).arg(n), QString());
    for (const Param& p : params())
        if (p.kind == ParamKind::StripGain || p.kind == ParamKind::StripMute || p.kind == ParamKind::StripSolo || p.kind == ParamKind::BusGain || p.kind == ParamKind::BusMute)
            values_.insert("midi_" + toName(QString::fromStdString(p.key)), QString());
    before_.fill(kSilence);
    after_.fill(kSilence);
    bus_.fill(kSilence);

    connect(&socket_, &QLocalSocket::connected, this, [this] {
        helloId_ = nextId_;
        send({{"op", "hello"}, {"protocol", 1}, {"client", "eightbus"}});
    });
    connect(&socket_, &QLocalSocket::readyRead, this, &Desk::read);
    connect(&socket_, &QLocalSocket::disconnected, this, &Desk::lostConnection);
    retry_.setInterval(500);
    connect(&retry_, &QTimer::timeout, this, &Desk::connectNow);
    flush_.setSingleShot(true);
    flush_.setInterval(8);
    connect(&flush_, &QTimer::timeout, this, &Desk::flush);
    retry_.start();
    connectNow();
}

// The socket reports a disconnect while it is being destroyed, when the lists are already gone.
Desk::~Desk() { socket_.disconnect(this); }

void Desk::connectNow() {
    if (socket_.state() == QLocalSocket::UnconnectedState) socket_.connectToServer(socketPath());
}

void Desk::lostConnection() {
    greeted_ = audio_ = false;
    pending_ = {};
    outputs_.clear();
    inputs_.clear();
    apps_.clear();
    connected_.clear();
    extras_.clear();
    before_.fill(kSilence);
    after_.fill(kSilence);
    bus_.fill(kSilence);
    ++tick_;
    emit runningChanged();
    emit devicesChanged();
    emit appsChanged();
    emit extrasChanged();
    emit metersChanged();
}

void Desk::read() {
    while (socket_.canReadLine()) handle(QJsonDocument::fromJson(socket_.readLine()).object());
}

void Desk::send(QJsonObject message) {
    message["id"] = nextId_++;
    socket_.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}

void Desk::handle(const QJsonObject& m) {
    const QString event = m["event"].toString();
    if (event == "meters") {
        follow(before_, m["before"].toArray());
        follow(after_, m["after"].toArray());
        follow(bus_, m["bus"].toArray());
        ++tick_;
        emit metersChanged();
    } else if (event == "changed") {
        // Our own changes are already on screen. Echoes would make a dragged fader jump back.
        if (m["origin"].toInt() != self_) applyValues(m["values"].toObject(), true);
    } else if (event == "devices") {
        audio_ = m["pipewire"].toBool();
        outputs_.clear();
        inputs_.clear();
        for (const auto& d : m["devices"].toArray()) (d.toObject()["direction"] == "input" ? inputs_ : outputs_).append(d.toObject().toVariantMap());
        connected_ = m["strips"].toObject().toVariantMap();
        connected_.insert(m["buses"].toObject().toVariantMap());
        emit devicesChanged();
    } else if (event == "apps") {
        apps_ = m["apps"].toArray().toVariantList();
        emit appsChanged();
    } else if (event == "extras") {
        extras_ = m["extras"].toObject().toVariantMap();
        emit extrasChanged();
    } else if (m["id"].toInt() == helloId_) {
        if (!m["ok"].toBool()) {
            setProblem(tr("This window and the running mixer are different versions. Stop the mixer and start it again."));
            return;
        }
        self_ = m["client"].toInt();
        greeted_ = true;
        setProblem({});
        // Subscribe first, so no change can slip between the full picture and the updates.
        send({{"op", "subscribe"}, {"topics", QJsonArray{"changes", "devices", "apps", "meters", "extras"}}});
        getId_ = nextId_;
        send({{"op", "get"}});
        emit runningChanged();
    } else if (!m["ok"].toBool()) {
        // The mixer refused something, so show what it really has.
        const QJsonObject error = m["error"].toObject();
        const QString code = error["code"].toString();
        const QString words = error.contains("message") ? error["message"].toString() : QString(code).replace('_', ' ');
        if (code == "cannot_play") setProblem(tr("Could not play that: %1.").arg(words));
        else if (code == "cannot_record") setProblem(tr("Could not record: %1.").arg(words));
        else if (code != "unknown_app") setProblem(tr("The mixer did not accept that change (%1).").arg(words));
        getId_ = nextId_;
        send({{"op", "get"}});
    } else if (m["id"].toInt() == getId_) {
        applyValues(m["values"].toObject(), true);
    }
}

void Desk::applyValues(const QJsonObject& changes, bool skipPending) {
    for (auto it = changes.begin(); it != changes.end(); ++it) {
        const QString name = toName(it.key());
        if (!values_.contains(name) || (skipPending && pending_.contains(it.key()))) continue;
        values_.insert(name, it->toVariant());
    }
    updateSolo();
}

void Desk::set(const QString& key, const QVariant& value) {
    if (!greeted_) return;
    setProblem({});
    const QString name = toName(key);
    if (values_.contains(name)) values_.insert(name, value);
    pending_[key] = QJsonValue::fromVariant(value);
    updateSolo();
    if (!flush_.isActive()) flush_.start();
}

void Desk::flush() {
    if (pending_.isEmpty() || !greeted_) return;
    // One message each, so a value that is refused does not hold back the others.
    for (auto it = pending_.begin(); it != pending_.end(); ++it) send({{"op", "set"}, {"values", QJsonObject{{it.key(), it.value()}}}});
    pending_ = {};
}

double Desk::strip(int strip, int channel, bool afterFader, int) const {
    return (afterFader ? after_ : before_)[static_cast<std::size_t>(inputPort(strip, channel))];
}

double Desk::bus(int bus, int channel, int) const { return bus_[static_cast<std::size_t>(outputPort(bus, channel))]; }

QVariantMap Desk::limits(const QString& key) const {
    const auto index = findParam(key.toStdString());
    if (!index) return {};
    const Param& p = params()[*index];
    return {{"min", p.min}, {"max", p.max}, {"def", p.def}};
}

QVariantList Desk::eqCurve(const QString& prefix, int points) const {
    constexpr double kRate = 48000;  // other rates differ only slightly, near the top
    std::array<Setting, kEqCells> bands{};
    for (int n = 0; n < kEqCells; ++n) {
        const QString key = prefix + QString::number(n + 1) + ".";
        const auto value = [&](const char* name) { return values_.value(toName(key + name)); };
        const auto index = findParam((key + "type").toStdString());
        if (!index) return {};
        const auto choices = params()[*index].choices;
        const auto type = std::find(choices.begin(), choices.end(), value("type").toString().toStdString()) - choices.begin();
        bands[n] = {value("on").toBool() ? 1.0f : 0.0f, static_cast<float>(type), value("freq").toFloat(), value("gain").toFloat(), value("q").toFloat()};
    }
    QVariantList curve;
    for (int i = 0; i < points; ++i) {
        const double freq = 20 * std::pow(1000.0, static_cast<double>(i) / (points - 1));
        double sum = 0;
        for (const Setting& band : bands) sum += EqCell::response(band, kRate, freq);
        curve.append(sum);
    }
    return curve;
}

void Desk::run(const QString& op, const QVariantMap& with) {
    if (!greeted_) return;
    setProblem({});
    flush();  // what was set before must count
    QJsonObject message = QJsonObject::fromVariantMap(with);
    message["op"] = op;
    send(message);
}

void Desk::play(const QString& file) {
    const QUrl url(file);
    run("play.start", {{"path", url.isLocalFile() ? url.toLocalFile() : file.startsWith("~/") ? QDir::homePath() + file.mid(1) : file}});
}

QVariantList Desk::recordings() const {
    QVariantList list;
    for (const QFileInfo& file : QDir(recordingsPath()).entryInfoList({"*.wav"}, QDir::Files, QDir::Time).mid(0, 50))
        list.append(QVariantMap{{"name", file.completeBaseName()}, {"path", file.absoluteFilePath()}});
    return list;
}

void Desk::openRecordings() {
    QDir().mkpath(recordingsPath());
    QDesktopServices::openUrl(QUrl::fromLocalFile(recordingsPath()));
}

QStringList Desk::addresses() const {
    QStringList list;
    for (const QHostAddress& a : QNetworkInterface::allAddresses())
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback()) list << a.toString();
    return list.mid(0, 2);
}

void Desk::startMixer() {
    // The installed mixer is a background service. A copy run from its build folder has none.
    if (QCoreApplication::applicationDirPath() != EIGHTBUS_BINDIR) return startDetached();
    auto* start = new QProcess(this);
    connect(start, &QProcess::finished, this, [this, start](int code, QProcess::ExitStatus status) {
        start->deleteLater();
        if (code != 0 || status != QProcess::NormalExit) startDetached();
    });
    connect(start, &QProcess::errorOccurred, this, [this, start](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        start->deleteLater();
        startDetached();  // no systemd here
    });
    start->start("systemctl", {"--user", "start", "eightbus.service"});
}

void Desk::startDetached() {
    // Detached: closing the window must not stop the sound.
    if (!QProcess::startDetached(QCoreApplication::applicationDirPath() + "/eightbusd", {})) setProblem(tr("Could not start eightbusd. It should be in the same folder as this program."));
}

void Desk::stopMixer() {
    if (greeted_) send({{"op", "stop"}});
}

void Desk::setProblem(const QString& text) {
    if (text == problem_) return;
    problem_ = text;
    emit problemChanged();
}

void Desk::updateSolo() {
    bool any = false;
    for (const auto name : kStripNames) any |= values_.value("strip_" + QString::fromLatin1(name.data()) + "_solo").toBool();
    if (any == solo_) return;
    solo_ = any;
    emit soloChanged();
}

}  // namespace eightbus

// Appearance belongs to this desktop, independent of mixer scenes and the daemon.
QStringList eightbus::Desk::barColours(const QString& slotName) const {
    return QSettings("eightbus", "appearance").value(slotName).toStringList();
}

void eightbus::Desk::saveBarColours(const QString& slotName, const QStringList& colours) {
    QSettings("eightbus", "appearance").setValue(slotName, colours);
}

QVariantMap eightbus::Desk::loadLayout() const {
    const auto bytes = QSettings("eightbus", "appearance").value("layout").toByteArray();
    return QJsonDocument::fromJson(bytes).object().toVariantMap();
}

void eightbus::Desk::saveLayout(const QVariantMap& layout) {
    QSettings("eightbus", "appearance").setValue("layout",
        QJsonDocument(QJsonObject::fromVariantMap(layout)).toJson(QJsonDocument::Compact));
}
