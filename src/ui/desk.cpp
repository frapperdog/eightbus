#include "ui/desk.hpp"

#include <sys/file.h>
#include <QFile>
#include <QIcon>
#include <QRegularExpression>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QProcess>
#include <QSettings>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>
#include <algorithm>
#include <cmath>

#include "dsp/processors.hpp"
#include "protocol/paths.hpp"
#include "ui/icons.hpp"

namespace eightbus {
namespace {
constexpr double kSilence = -100;
struct Option { const char* key; int initial; std::initializer_list<int> choices; };
const Option options[] = {
    {"tray", 1, {0,1}},
    {"appPeaks", 0, {0,1}}, {"confirmStop", 1, {0,1}}, {"minimise", 0, {0,1}}, {"scale", 100, {80,90,100,110,125,150}},
    {"hold", 1000, {0,500,1000,2000,5000}}, {"decay", 20, {10,20,30,40}},
    {"clip", 0, {0,2,5,10}}, {"wheel", 10, {1,5,10,20,30}}, {"fine", 1, {1,2,5}}
};
QString loginPath() {
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/autostart/eightbus-window.desktop";
}
const QByteArray loginEntry =
    "[Desktop Entry]\nType=Application\nName=Eightbus\nExec=/usr/bin/eightbus --login\nIcon=eightbus\n";

bool processor(ParamKind k) {
    switch (k) {
    case ParamKind::Denoise: case ParamKind::Gate: case ParamKind::Comp: case ParamKind::Pitch:
    case ParamKind::StripEq: case ParamKind::StripEqOn: case ParamKind::FixedEq: case ParamKind::StripLimiter:
        return true;
    default: return false;
    }
}
QJsonValue defaultValue(const Param& p) {
    if (p.type == ParamType::Switch) return p.def != 0;
    if (p.type == ParamType::Choice) return QString::fromLatin1(p.choices[static_cast<int>(p.def)].data());
    return p.def;
}

QVariantList withIcons(const QJsonArray& apps) {
    QVariantList list;
    for (const auto& item : apps) {
        QVariantMap app = item.toObject().toVariantMap();
        const auto profile = app["profile"].toMap();
        app["originalName"] = app["name"];
        app["originalImage"] = appIconSource(app["icon"].toString(), app["app"].toString(), app["name"].toString());
        const auto icon = profile.value("icon", app["icon"]).toString();
        app["image"] = profile.contains("icon") ? QVariant(appIconSource(icon, app["app"].toString(), app["name"].toString())) : app["originalImage"];
        if (!profile.value("label").toString().isEmpty()) app["name"] = profile["label"];
        list.append(app);
    }
    return list;
}

QString toName(QString key) { return key.replace('.', '_'); }

template <std::size_t N>
void follow(std::array<double, N>& shown, const QJsonArray& now, double fall) {
    for (std::size_t i = 0; i < N; ++i) shown[i] = std::max(now.at(static_cast<int>(i)).toDouble(kSilence), shown[i] - fall);
}
}  // namespace

Desk::Desk(QObject* parent) : QObject(parent) {
    QSettings prefs("eightbus", "preferences");
    for (const auto& option : options) {
        const int value = prefs.value(option.key, option.initial).toInt();
        preferences_[option.key] = std::find(option.choices.begin(), option.choices.end(), value) != option.choices.end()
            ? value : option.initial;
    }
    preferences_["login"] = QFile::exists(loginPath()) ? 1 : 0;
    decay_ = preferences_["decay"].toDouble() / 30;
    // In one go: Qt rebuilds its whole table for every name added alone, which took seconds.
    QVariantHash start;
    for (const Param& p : params())
        start.insert(toName(QString::fromStdString(p.key)), p.type == ParamType::Switch ? QVariant(p.def != 0)
                       : p.type == ParamType::Choice ? QVariant(QString::fromLatin1(p.choices[static_cast<std::size_t>(p.def)].data())) : QVariant(p.def));
    for (int s = 0; s < kStrips; ++s) {
        const QString base = "strip_" + QString::fromLatin1(kStripNames[s].data());
        start.insert(base + "_label", QString());
        if (s < kPhysicalStrips) start.insert(base + "_device", QString());
    }
    for (int b = 0; b < kHardwareBuses; ++b) start.insert("bus_" + QString::fromLatin1(kBusNames[b].data()) + "_device", QString());
    for (int n = 1; n <= kNetworkStreams; ++n)
        for (const char* name : {"net_in_%1_name", "net_in_%1_from", "net_out_%1_name", "net_out_%1_to"}) start.insert(QString(name).arg(n), QString());
    for (const Param& p : params())
        if (p.kind == ParamKind::StripGain || p.kind == ParamKind::StripMute || p.kind == ParamKind::StripSolo || p.kind == ParamKind::BusGain || p.kind == ParamKind::BusMute)
            start.insert("midi_" + toName(QString::fromStdString(p.key)), QString());
    values_.insert(start);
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
    restartTimeout_.setSingleShot(true);
    connect(&restartTimeout_, &QTimer::timeout, this, [this] {
        waitForExit_.stop();
        setProblem(tr("Mixer restart timed out. Check the mixer status and try again."));
        emit restartingChanged();
    });
    // The daemon closes its control socket before releasing its process lock.
    // Wait for the lock instead of racing shutdown or launching a second mixer.
    connect(&waitForExit_, &QTimer::timeout, this, [this] {
        QFile lock(runtimeDir() + "/lock");
        if (!lock.open(QIODevice::ReadOnly) || flock(lock.handle(), LOCK_EX | LOCK_NB) != 0) return;
        lock.close();
        waitForExit_.stop();
        startMixer();
    });
    retry_.start();
    connectNow();
}

// The socket reports a disconnect while it is being destroyed, when the lists are already gone.
Desk::~Desk() { socket_.disconnect(this); }

void Desk::connectNow() {
    if (socket_.state() == QLocalSocket::UnconnectedState) socket_.connectToServer(socketPath());
}

void Desk::lostConnection() {
    if (greeted_ && restarting()) waitForExit_.start(80);
    greeted_ = audio_ = profilesAvailable_ = false;
    appPeaks_.clear();
    diagnostics_.clear();
    emit diagnosticsChanged();
    sampleRate_ = quantum_ = 0;
    emit formatChanged();
    pending_ = {};
    outputs_.clear();
    inputs_.clear();
    apps_.clear();
    savedApps_.clear();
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

QString Desk::themeIcon(const QString& name) const {
    static const QRegularExpression valid(QStringLiteral("\\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,95}\\z"));
    if (!valid.match(name).hasMatch() || !QIcon::hasThemeIcon(name)) return {};
    return "image://appicon/" + name;
}

void Desk::watchApps(bool enabled) {
    if (watchApps_ == enabled) return;
    watchApps_ = enabled;
    if (!enabled) appPeaks_.clear();
    if (greeted_ && metersActive_ && profilesAvailable_)
        send({{"op","subscribe"}, {"topics",QJsonArray{"meters"}}, {"appPeaks",enabled}});
}

void Desk::trackWindow(QWindow* window) {
    window_ = window;
    connect(window, &QWindow::visibilityChanged, this, &Desk::updateMeters);
    window->installEventFilter(this);
    updateMeters();
}

// Wayland does not tell a program that it was minimised. It only stops asking for pictures,
// which Qt reports as the window no longer being exposed.
bool Desk::eventFilter(QObject* object, QEvent* event) {
    if (object == window_ && event->type() == QEvent::Expose) updateMeters();
    return QObject::eventFilter(object, event);
}

void Desk::updateMeters() {
    if (window_) setMetersActive(window_->isExposed() && window_->visibility() != QWindow::Minimized);
}

void Desk::setMetersActive(bool active) {
    if (metersActive_ == active) return;
    metersActive_ = active;
    if (!active) appPeaks_.clear();
    if (greeted_) send({{"op", "subscribe"}, {"topics", QJsonArray{"meters"}}, {"enabled", active}, {"appPeaks", watchApps_}});
}

void Desk::handle(const QJsonObject& m) {
    if (lastAppRequest_ && m["id"].toInt() == lastAppRequest_) {
        const int id = lastAppRequest_;
        lastAppRequest_ = 0;
        const auto error = m["error"].toObject()["code"].toString().replace('_', ' ');
        emit appReply(id, error, m["skipped"].toInt(), m["streams"].toInt());
    }
    if (m.contains("buffer")) {  // the answer to a new buffer size, which need not wait for the next reading
        diagnostics_["buffer"] = m["buffer"].toObject().toVariantMap();
        emit diagnosticsChanged();
    }
    const QString event = m["event"].toString();
    if (event == "meters") {
        if (!metersActive_) return;  // In-flight frames and older mixers.
        if (m.contains("diagnostics")) {
            diagnostics_ = m["diagnostics"].toObject().toVariantMap();
            emit diagnosticsChanged();
        }
        if (watchApps_) {
            const auto peaks = m["peaks"].toObject();
            QHash<QString, double> next;
            for (auto i = peaks.begin(); i != peaks.end(); ++i)
                next[i.key()] = std::max(i->toDouble(-100), appPeaks_.value(i.key(), -100) - decay_);
            appPeaks_.swap(next);
        }
        const int rate = m["rate"].toInt(), frames = m["frames"].toInt();
        if (sampleRate_ != rate || quantum_ != frames) {
            sampleRate_ = rate;
            quantum_ = frames;
            emit formatChanged();
        }
        follow(before_, m["before"].toArray(), decay_);
        follow(after_, m["after"].toArray(), decay_);
        follow(bus_, m["bus"].toArray(), decay_);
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
        apps_ = withIcons(m["apps"].toArray());
        savedApps_ = withIcons(m["saved"].toArray());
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
        profilesAvailable_ = m["appProfiles"].toBool();
        greeted_ = true;
        if (restarting()) {
            waitForExit_.stop();
            restartTimeout_.stop();
            emit restartingChanged();
        }
        setProblem({});
        // Subscribe first, so no change can slip between the full picture and the updates.
        QJsonArray topics{"changes", "devices", "apps", "extras"};
        if (metersActive_) topics.append("meters");
        send({{"op", "subscribe"}, {"topics", topics}, {"appPeaks", watchApps_}});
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

QString Desk::systemInfo() const {
    return QSysInfo::prettyProductName() + " · " + QSysInfo::currentCpuArchitecture() + " · Qt " + qVersion();
}

bool Desk::option(const QString& key, int value) {
    if (key == "login") {
        // The per-user desktop entry opens the window only. Never mask the mixer service.
        const QString path = loginPath();
        QFile old(path);
        if (old.exists() && (!old.open(QIODevice::ReadOnly) || old.readAll() != loginEntry)) return false;
        old.close();
        if (value) {
            if (!QFile::exists("/usr/bin/eightbus") || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(loginEntry) != loginEntry.size() || !file.commit()) return false;
        } else if (old.exists() && !old.remove()) return false;
    } else {
        bool valid = false;
        for (const auto& item : options)
            if (key == item.key && std::find(item.choices.begin(), item.choices.end(), value) != item.choices.end()) valid = true;
        if (!valid) return false;
        QSettings prefs("eightbus", "preferences");
        prefs.setValue(key, value);
        prefs.sync();
        if (prefs.status() != QSettings::NoError) return false;
    }
    preferences_[key] = value;
    decay_ = preferences_["decay"].toDouble() / 30;
    emit preferencesChanged();
    return true;
}

void Desk::copyProcessing(int strip) {
    if (!greeted_ || strip < 0 || strip >= kStrips) return;
    clipboard_ = {};
    for (const auto& p : params()) {
        if (p.strip != strip || !processor(p.kind)) continue;
        const auto key = QString::fromStdString(p.key);
        clipboard_[key.section('.', 2)] = QJsonValue::fromVariant(values_.value(toName(key)));
    }
    copied_ = strip;
    emit copiedChanged();
}

void Desk::applyProcessing(int strip, bool reset) {
    if (!greeted_ || strip < 0 || strip >= kStrips) return;
    if (!reset && (copied_ < 0 || (copied_ < kPhysicalStrips) != (strip < kPhysicalStrips))) return;
    QJsonObject changes;
    for (const auto& p : params()) {
        if (p.strip != strip || !processor(p.kind)) continue;
        const auto key = QString::fromStdString(p.key);
        changes[key] = reset ? defaultValue(p) : clipboard_.value(key.section('.', 2));
    }
    // Validate the complete processor chain in a single daemon transaction.
    flush();
    applyValues(changes, false);
    send({{"op", "set"}, {"values", changes}});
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

int Desk::run(const QString& op, const QVariantMap& with) {
    if (!greeted_) return 0;
    setProblem({});
    flush();  // what was set before must count
    QJsonObject message = QJsonObject::fromVariantMap(with);
    message["op"] = op;
    const int id = nextId_;
    if (op.startsWith("app.")) lastAppRequest_ = id;
    send(message);
    return id;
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
    if (!greeted_) return;
    flush();
    send({{"op", "stop"}});
}

void Desk::restartMixer() {
    if (!greeted_ || restarting()) return;
    restartTimeout_.start(12000);
    emit restartingChanged();
    stopMixer();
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
