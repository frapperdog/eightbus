#include "daemon/extras.hpp"

#include <arpa/inet.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <cmath>

#include "protocol/paths.hpp"

namespace eightbus {
namespace {

QString text(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<int>(s.size())); }

QJsonObject problem(const char* code, const QString& path, const std::string& why) {
    return {{"code", code}, {"key", path}, {"message", QString::fromStdString(why)}};
}

uint32_t address(const QString& ip) {
    in_addr a{};
    return inet_pton(AF_INET, ip.toLatin1().constData(), &a) == 1 ? a.s_addr : 0;
}

QString address(uint32_t ip) {
    char out[INET_ADDRSTRLEN];
    return ip && inet_ntop(AF_INET, &ip, out, sizeof out) ? QString::fromLatin1(out) : QString();
}

QString nameOf(NetworkState::Stage stage) {
    static constexpr const char* names[]{"off", "waiting", "playing", "sending", "no_address", "wrong_kind", "wrong_rate", "port_taken", "unreachable"};
    return names[stage];
}

QString nameOf(Hotkeys::State state) {
    static constexpr const char* names[]{"off", "waiting", "asking", "ready", "refused", "unsupported"};
    return names[state];
}

double tenth(double seconds) { return std::floor(seconds * 10) / 10; }

}  // namespace

Extras::Extras(Engine& engine, Graph& graph, Console& console) : console_(console), graph_(graph), recorder_(engine), player_(engine), network_(engine) {
    connect(&console_, &Console::valuesChanged, this, [this](int, int, const QJsonObject& values) { onValues(values); });
    connect(&console_, &Console::scenesChanged, this, &Extras::look);
    connect(&graph_, &Graph::devicesChanged, this, &Extras::look);
    connect(&hotkeys_, &Hotkeys::changed, this, &Extras::look);
    connect(&hotkeys_, &Hotkeys::pressed, this, &Extras::press);
    look_.setInterval(200);
    connect(&look_, &QTimer::timeout, this, &Extras::look);
    look_.start();
    midiTimer_.setInterval(10);
    connect(&midiTimer_, &QTimer::timeout, this, &Extras::readMidi);
    learnTimer_.setSingleShot(true);
    learnTimer_.setInterval(30000);
    connect(&learnTimer_, &QTimer::timeout, this, [this] { learn({}); });
    updateNetwork();
    updateMidi();
    updateHotkeys(false);
}

void Extras::onValues(const QJsonObject& values) {
    const auto any = [&](const char* prefix) {
        for (auto it = values.begin(); it != values.end(); ++it)
            if (it.key().startsWith(prefix)) return true;
        return false;
    };
    if (any("net.")) updateNetwork();
    if (any("midi.")) updateMidi();
    if (any("hotkey.")) updateHotkeys(true);
    if (values.contains("player.loop")) player_.setLoop(values["player.loop"].toBool());
    if (any("hotkey.scene.")) look();
}

// Tells everyone who listens when anything has changed.
void Extras::look() {
    if (recorder_.running() && recorder_.failed()) recordProblem_ = QString::fromStdString(recorder_.stop());
    const QJsonObject current = now();
    if (current == last_) return;
    last_ = current;
    emit changed(current);
}

QJsonObject Extras::now() const {
    const NetworkState net = network_.state();
    const auto streams = [](const auto& all) {
        QJsonArray list;
        for (const auto& s : all) {
            QJsonObject o{{"state", nameOf(s.stage)}};
            if (s.stage == NetworkState::Playing) {
                o["from"] = address(s.from);
                o["rate"] = s.rate;
                o["channels"] = s.channels;
                o["lost"] = static_cast<int>(s.lost);
                o["gaps"] = static_cast<int>(s.gaps);
            }
            list.append(o);
        }
        return list;
    };
    QJsonArray scenes;
    for (const QString& name : console_.scenes()) scenes.append(QJsonObject{{"name", name}, {"hotkey", console_.sceneHotkeys().contains(name)}});
    QJsonObject keys;
    for (auto it = hotkeys_.keys().begin(); it != hotkeys_.keys().end(); ++it) keys[it.key()] = it.value();
    return {{"recorder", QJsonObject{{"on", recorder_.running()}, {"file", recordFile_}, {"seconds", tenth(recorder_.seconds())}, {"lost", tenth(recorder_.lostSeconds() + 0.09)}, {"problem", recordProblem_}}},
            {"player", QJsonObject{{"on", player_.running()}, {"file", playFile_}, {"seconds", tenth(player_.seconds())}, {"length", tenth(player_.length())}}},
            {"net", QJsonObject{{"in", streams(net.in)}, {"out", streams(net.out)}}},
            {"midi", QJsonObject{{"devices", QJsonArray::fromStringList(graph_.midiDevices())}, {"learning", learning_}}},
            {"hotkeys", QJsonObject{{"state", nameOf(hotkeys_.state())}, {"keys", keys}}},
            {"scenes", scenes}};
}

// --- Recorder and player ---

QJsonObject Extras::record(const QString& wanted) {
    const int bus = static_cast<int>(console_.number("recorder.bus"));
    QString path = wanted;
    if (path.isEmpty()) {
        QDir().mkpath(recordingsPath());
        const QString base = recordingsPath() + "/" + QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss") + " " + text(kBusNames[static_cast<std::size_t>(bus)]);
        path = base + ".wav";
        for (int n = 2; QFileInfo::exists(path); ++n) path = base + " " + QString::number(n) + ".wav";
    }
    if (!QDir::isAbsolutePath(path)) return problem("cannot_record", path, "the path must be complete");
    static constexpr SampleFormat formats[]{SampleFormat::Int24, SampleFormat::Int16, SampleFormat::Float32};
    const std::string why = recorder_.start(QFile::encodeName(path).toStdString(), bus, static_cast<int>(console_.number("recorder.channels")), formats[static_cast<int>(console_.number("recorder.format"))]);
    if (!why.empty()) return problem("cannot_record", path, why);
    recordFile_ = path;
    recordProblem_.clear();
    look();
    return {};
}

void Extras::stopRecording() {
    if (recorder_.running()) recordProblem_ = QString::fromStdString(recorder_.stop());
    look();
}

QJsonObject Extras::play(const QString& path) {
    if (!QDir::isAbsolutePath(path)) return problem("cannot_play", path, "the path must be complete");
    const std::string why = player_.start(QFile::encodeName(path).toStdString(), kPhysicalStrips + static_cast<int>(console_.number("player.strip")), console_.number("player.loop") != 0);
    if (!why.empty()) return problem("cannot_play", path, why);
    playFile_ = path;
    look();
    return {};
}

void Extras::stopPlaying() {
    player_.stop();
    look();
}

// --- Network ---

void Extras::updateNetwork() {
    NetworkSettings s;
    const auto name = [&](const QString& key, int n) {
        const QString given = console_.word(key);
        return (given.isEmpty() ? QString("Stream%1").arg(n) : given).toStdString();
    };
    s.port = static_cast<int>(console_.number("net.port"));
    for (int n = 0; n < kNetworkStreams; ++n) {
        const std::string in = "net.in." + std::to_string(n + 1) + ".", out = "net.out." + std::to_string(n + 1) + ".";
        const QString inText = QString::fromStdString(in), outText = QString::fromStdString(out);
        s.in[n] = {console_.number(in + "on") != 0, static_cast<int>(console_.number(in + "strip")), name(inText + "name", n + 1), address(console_.word(inText + "from"))};
        s.out[n] = {console_.number(out + "on") != 0, static_cast<int>(console_.number(out + "bus")), name(outText + "name", n + 1), address(console_.word(outText + "to")),
                    static_cast<int>(console_.number(out + "port")), static_cast<int>(console_.number(out + "channels")),
                    console_.number(out + "format") == 0 ? SampleFormat::Int16 : SampleFormat::Int24};
    }
    network_.set(s);
}

// --- MIDI ---

QJsonObject Extras::learn(const QString& key) {
    if (!key.isEmpty() && !console_.texts().contains("midi." + key)) return {{"code", "cannot_learn"}, {"key", key}};
    learning_ = key;
    if (key.isEmpty()) learnTimer_.stop();
    else learnTimer_.start();
    updateMidi();
    look();
    return {};
}

void Extras::updateMidi() {
    controls_.clear();
    for (auto it = console_.texts().lower_bound("midi."); it != console_.texts().end() && it->first.startsWith("midi."); ++it)
        if (!it->second.isEmpty()) controls_.emplace(it->second, it->first.mid(5));
    // Controllers stay untouched until someone wants to use one.
    const bool wanted = !controls_.empty() || !learning_.isEmpty();
    graph_.setMidi(wanted);
    if (wanted && !midiTimer_.isActive()) midiTimer_.start();
    if (!wanted) midiTimer_.stop();
}

void Extras::readMidi() {
    QJsonObject changes;
    MidiMessage m{};
    while (graph_.nextMidi(m)) {
        const QString channel = QString::number((m.status & 0x0f) + 1);
        QString control;
        double position = 0;
        bool pushed = false;
        switch (m.status & 0xf0) {
            case 0x90:
                control = "note " + channel + " " + QString::number(m.first);
                pushed = m.second > 0;
                break;
            case 0xb0: {
                if (m.first >= 120) continue;  // "all notes off" and the like
                control = "cc " + channel + " " + QString::number(m.first);
                position = m.second / 127.0;
                int& before = lastValue_[control];
                pushed = before < 64 && m.second >= 64;
                before = m.second;
                break;
            }
            case 0xe0:
                control = "bend " + channel;
                position = (m.second * 128 + m.first) / 16383.0;
                break;
            default: continue;
        }
        if (!learning_.isEmpty()) {
            const bool level = learning_.endsWith(".gain"), note = control.startsWith("note"), bend = control.startsWith("bend");
            if (level ? note : bend || !pushed) continue;
            // One control moves one thing. Learning it again moves it over.
            QJsonObject update;
            for (auto [it, last] = controls_.equal_range(control); it != last; ++it) update["midi." + it->second] = QString();
            update["midi." + learning_] = control;
            learning_.clear();
            learnTimer_.stop();
            console_.set(update, 0);
            look();
            continue;
        }
        for (auto [it, last] = controls_.equal_range(control); it != last; ++it) {
            if (it->second.endsWith(".gain")) changes[it->second] = std::round(faderToDb(position) * 10) / 10;
            else if (pushed) console_.toggle(it->second, 0);
        }
    }
    if (!changes.isEmpty()) console_.set(changes, 0);
}

// --- Hotkeys ---

QString Extras::describe(const QString& id) const {
    const QStringList part = id.split('.');
    if (part[0] == "scene") return tr("Load scene \"%1\"").arg(id.mid(6));
    if (part[0] == "bus") return tr("Mute bus %1").arg(part[1]);
    const QString label = console_.word("strip." + part[1] + ".label");
    const QString strip = !label.isEmpty() ? label : (part[1].startsWith("in") ? tr("Input %1") : tr("Virtual %1")).arg(part[1].back());
    if (part[2] == "route") return tr("Connect %1 to %2").arg(strip, part[3]);
    return (part[2] == "mute" ? tr("Mute %1") : tr("Solo %1")).arg(strip);
}

void Extras::updateHotkeys(bool asked) {
    QMap<QString, QString> actions;
    for (const Param& p : params())
        if (p.kind == ParamKind::Extra && p.key.starts_with("hotkey.") && console_.number(p.key) != 0) {
            const QString id = QString::fromStdString(p.key.substr(7));
            actions[id] = describe(id);
        }
    for (const QString& scene : console_.sceneHotkeys()) actions["scene." + scene] = describe("scene." + scene);
    hotkeys_.setActions(actions, asked);
}

void Extras::press(const QString& id) {
    if (id.startsWith("scene.")) console_.loadScene(id.mid(6));
    else console_.toggle(id, 0);
}

}  // namespace eightbus
