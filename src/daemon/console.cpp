#include "daemon/console.hpp"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QUrl>
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

#include "daemon/state.hpp"
#include "media/vban.hpp"

namespace eightbus {
namespace {

QString text(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<int>(s.size())); }

constexpr int kMaxLabel = 32;

// Values that are text rather than numbers.
struct TextKey {
    enum Kind { StripDevice, BusDevice, StripLabel, StreamName, Address, MidiLevel, MidiSwitch } kind;
    int index = 0;
};

const std::map<QString, TextKey>& textKeys() {
    static const auto keys = [] {
        std::map<QString, TextKey> all;
        for (int s = 0; s < kStrips; ++s) {
            const QString strip = "strip." + text(kStripNames[s]) + ".";
            if (s < kPhysicalStrips) all[strip + "device"] = {TextKey::StripDevice, s};
            all[strip + "label"] = {TextKey::StripLabel, s};
        }
        for (int b = 0; b < kHardwareBuses; ++b) all["bus." + text(kBusNames[b]) + ".device"] = {TextKey::BusDevice, b};
        for (int n = 1; n <= kNetworkStreams; ++n) {
            all[QString("net.in.%1.name").arg(n)] = all[QString("net.out.%1.name").arg(n)] = {TextKey::StreamName};
            all[QString("net.in.%1.from").arg(n)] = all[QString("net.out.%1.to").arg(n)] = {TextKey::Address};
        }
        // Which MIDI control moves what.
        for (const Param& p : params()) {
            if (p.kind == ParamKind::StripGain || p.kind == ParamKind::BusGain) all["midi." + QString::fromStdString(p.key)] = {TextKey::MidiLevel};
            if (p.kind == ParamKind::StripMute || p.kind == ParamKind::StripSolo || p.kind == ParamKind::BusMute) all["midi." + QString::fromStdString(p.key)] = {TextKey::MidiSwitch};
        }
        return all;
    }();
    return keys;
}

// Returns an error code, or nothing. Tidies the text on the way.
const char* checkText(TextKey::Kind kind, QString& text) {
    switch (kind) {
        case TextKey::StripDevice:
        case TextKey::BusDevice: return text.startsWith("eightbus.") ? "own_device" : nullptr;
        case TextKey::StripLabel: text = text.simplified(); return text.size() > kMaxLabel ? "too_long" : nullptr;
        case TextKey::StreamName: {
            text = text.trimmed();
            const bool plain = std::all_of(text.begin(), text.end(), [](QChar c) { return c.unicode() >= 32 && c.unicode() < 127; });
            return !plain ? "wrong_characters" : text.size() > static_cast<int>(vban::kMostName) ? "too_long" : nullptr;
        }
        case TextKey::Address: {
            static const QRegularExpression four("^(\\d{1,3})\\.(\\d{1,3})\\.(\\d{1,3})\\.(\\d{1,3})$");
            text = text.trimmed();
            if (text.isEmpty()) return nullptr;
            const auto match = four.match(text);
            for (int i = 1; i <= 4; ++i)
                if (!match.hasMatch() || match.captured(i).toInt() > 255) return "wrong_address";
            return nullptr;
        }
        default: {
            // "cc <channel> <number>", "note <channel> <number>" for switches, "bend <channel>" for levels
            static const QRegularExpression pattern("^(?:(cc|note) (\\d+) (\\d+)|bend (\\d+))$");
            if (text.isEmpty()) return nullptr;
            const auto match = pattern.match(text);
            const bool bend = match.captured(1).isEmpty();
            const int channel = match.captured(bend ? 4 : 2).toInt();
            if (!match.hasMatch() || channel < 1 || channel > 16 || match.captured(3).toInt() > 127) return "wrong_control";
            return (kind == TextKey::MidiLevel ? match.captured(1) == "note" : bend) ? "wrong_control" : nullptr;
        }
    }
}

const QString kSceneHotkey = "hotkey.scene.";

QJsonObject errorFor(const QString& key, const char* code) { return {{"code", code}, {"key", key}}; }
QJsonObject outOfRange(const QString& key, double min, double max) {
    QJsonObject error = errorFor(key, "out_of_range");
    error["min"] = min;
    error["max"] = max;
    return error;
}

// app.<id>.volume (0-100) and app.<id>.mute belong to the running app, so they are not saved here.
struct AppKey {
    uint32_t id;
    bool volume;
};

std::optional<AppKey> parseAppKey(const QString& key) {
    static const QRegularExpression pattern("^app\\.(\\d+)\\.(volume|mute)$");
    const auto match = pattern.match(key);
    if (!match.hasMatch()) return std::nullopt;
    return AppKey{match.captured(1).toUInt(), match.captured(2) == "volume"};
}

QJsonValue toJson(const Param& p, double value) {
    if (p.type == ParamType::Switch) return value != 0;
    if (p.type == ParamType::Choice) return text(p.choices[static_cast<std::size_t>(value)]);
    return value;
}

// Returns an error, or an empty object and the value.
QJsonObject fromJson(const Param& p, const QJsonValue& json, double& value) {
    const QString key = QString::fromStdString(p.key);
    if (p.type == ParamType::Switch) {
        if (!json.isBool()) return errorFor(key, "wrong_type");
        value = json.toBool();
    } else if (p.type == ParamType::Choice) {
        if (!json.isString()) return errorFor(key, "wrong_type");
        const auto found = std::find(p.choices.begin(), p.choices.end(), json.toString().toStdString());
        if (found == p.choices.end()) {
            QJsonArray choices;
            for (const auto choice : p.choices) choices.append(text(choice));
            QJsonObject error = errorFor(key, "unknown_choice");
            error["choices"] = choices;
            return error;
        }
        value = static_cast<double>(found - p.choices.begin());
    } else {
        if (!json.isDouble()) return errorFor(key, "wrong_type");
        value = json.toDouble();
        if (!(value >= p.min && value <= p.max) || (p.whole && value != std::floor(value))) return outOfRange(key, p.min, p.max);
    }
    return {};
}

}  // namespace

Console::Console(Engine& engine, Graph& graph, QString statePath, QString scenesPath)
    : engine_(engine), graph_(graph), statePath_(std::move(statePath)), scenesPath_(std::move(scenesPath)) {
    for (const auto& [key, which] : textKeys()) texts_[key];
    for (const Param& p : params()) values_.push_back(p.def);
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(500);
    connect(&saveTimer_, &QTimer::timeout, this, &Console::save);
    flushTimer_.setSingleShot(true);
    flushTimer_.setInterval(5);
    connect(&flushTimer_, &QTimer::timeout, this, &Console::apply);
    load();
    apply();
}

void Console::load() {
    const LoadResult loaded = loadState(statePath_);
    if (!loaded.setAside.isEmpty()) qWarning() << "saved state was unreadable, moved to" << loaded.setAside;
    // One key at a time, so a value this version does not know cannot discard the rest.
    for (auto it = loaded.values.begin(); it != loaded.values.end(); ++it) {
        const QJsonObject error = set({{it.key(), it.value()}}, 0);
        if (!error.isEmpty()) qWarning() << "ignored saved value" << it.key() << error["code"].toString();
    }
    saveTimer_.stop();
}

void Console::apply() {
    engine_.setValues(values_);
    if (!engine_.flush()) flushTimer_.start();
}

QJsonObject Console::set(const QJsonObject& changes, int origin) {
    struct Update {
        int param = -1;
        double value = 0;
        std::optional<TextKey> textKey;
        std::optional<AppKey> app;
        QString key, text;
    };
    std::vector<Update> updates;
    QJsonObject accepted;
    for (auto it = changes.begin(); it != changes.end(); ++it) {
        const QString& key = it.key();
        Update update;
        update.key = key;
        accepted[key] = it.value();
        if (const auto known = textKeys().find(key); known != textKeys().end()) {
            if (!it->isString() && !it->isNull()) return errorFor(key, "wrong_type");
            update.textKey = known->second;
            update.text = it->toString();
            if (const char* wrong = checkText(known->second.kind, update.text)) return errorFor(key, wrong);
            accepted[key] = update.text;
        } else if (const auto app = parseAppKey(key)) {
            if (!graph_.hasApp(app->id)) return errorFor(key, "unknown_app");
            if (app->volume ? !it->isDouble() : !it->isBool()) return errorFor(key, "wrong_type");
            update.app = app;
            update.value = app->volume ? it->toDouble() : it->toBool();
            if (!(update.value >= 0 && update.value <= 100)) return outOfRange(key, 0, 100);
        } else if (const auto index = findParam(key.toStdString())) {
            update.param = *index;
            if (const QJsonObject error = fromJson(params()[*index], it.value(), update.value); !error.isEmpty()) return error;
        } else if (key.startsWith(kSceneHotkey)) {
            if (!it->isBool()) return errorFor(key, "wrong_type");
            if (!QFile::exists(scenePath(key.mid(kSceneHotkey.size())))) return errorFor(key, "unknown_scene");
            update.value = it->toBool();
        } else {
            return errorFor(key, "unknown_key");
        }
        updates.push_back(update);
    }
    if (updates.empty()) return {};

    for (const Update& u : updates) {
        if (u.app) {
            if (u.app->volume) graph_.setAppVolume(u.app->id, u.value / 100);
            else graph_.setAppMute(u.app->id, u.value != 0);
        } else if (u.param >= 0) {
            values_[u.param] = u.value;
        } else if (!u.textKey) {
            const QString scene = u.key.mid(kSceneHotkey.size());
            if (u.value != 0) sceneHotkeys_.insert(scene);
            else sceneHotkeys_.erase(scene);
        } else {
            texts_[u.key] = u.text;
            if (u.textKey->kind == TextKey::StripDevice) graph_.bindStrip(u.textKey->index, u.text);
            if (u.textKey->kind == TextKey::BusDevice) graph_.bindBus(u.textKey->index, u.text);
        }
    }
    apply();
    ++revision_;
    if (!saveTimer_.isActive()) saveTimer_.start();
    emit valuesChanged(revision_, origin, accepted);
    return {};
}

double Console::number(const std::string& key) const { return values_[static_cast<std::size_t>(findParam(key).value())]; }

QJsonObject Console::toggle(const QString& key, int origin) {
    const auto index = findParam(key.toStdString());
    if (!index) return errorFor(key, "unknown_key");
    if (params()[*index].type != ParamType::Switch) return errorFor(key, "wrong_type");
    return set({{key, values_[*index] == 0}}, origin);
}

QJsonObject Console::get(const QStringList& patterns) const {
    const auto wanted = [&](const std::string& key) {
        if (patterns.isEmpty()) return true;
        for (const QString& pattern : patterns)
            if (globMatch(pattern.toStdString(), key)) return true;
        return false;
    };
    QJsonObject result;
    const auto all = params();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (wanted(all[i].key)) result[text(all[i].key)] = toJson(all[i], values_[i]);
    for (const auto& [key, which] : textKeys())
        if (wanted(key.toStdString())) result[key] = texts_.at(key);
    for (const QString& scene : sceneHotkeys_)
        if (wanted((kSceneHotkey + scene).toStdString())) result[kSceneHotkey + scene] = true;
    return result;
}

QJsonObject Console::status() const {
    QJsonObject strips, buses, delays;
    for (int s = 0; s < kStrips; ++s) strips[text(kStripNames[s])] = graph_.stripConnected(s);
    // Processors that need to hear ahead make their strip late. Nothing else does.
    for (int s = 0; s < kPhysicalStrips; ++s) {
        const std::string strip = "strip." + std::string(kStripNames[s]) + ".";
        double late = 0;
        if (number(strip + "denoise.on") != 0 && number(strip + "denoise.amount") > 0) late += Denoiser::kMilliseconds;
        if (number(strip + "pitch.on") != 0) late += PitchShifter::kMilliseconds;
        if (late > 0) delays[text(kStripNames[s])] = late;
    }
    for (int b = 0; b < kBuses; ++b) buses[text(kBusNames[b])] = graph_.busConnected(b);
    return {{"pipewire", graph_.connected()}, {"strips", strips}, {"buses", buses}, {"added_ms", delays}, {"values", nonDefaults()}, {"rev", revision_}};
}

QJsonObject Console::nonDefaults() const {
    QJsonObject result;
    const auto all = params();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (values_[i] != all[i].def) result[text(all[i].key)] = toJson(all[i], values_[i]);
    for (const auto& [key, which] : textKeys())
        if (!texts_.at(key).isEmpty()) result[key] = texts_.at(key);
    for (const QString& scene : sceneHotkeys_) result[kSceneHotkey + scene] = true;
    return result;
}

// --- Scenes ---

QString Console::scenePath(const QString& name) const {
    // Encoded, so that a name can hold any character without leaving the folder.
    return scenesPath_ + "/" + QString::fromLatin1(QUrl::toPercentEncoding(name, {}, ".")) + ".json";
}

QStringList Console::scenes() const {
    QStringList names;
    for (const QString& file : QDir(scenesPath_).entryList({"*.json"}, QDir::Files)) names << QUrl::fromPercentEncoding(file.chopped(5).toLatin1());
    std::sort(names.begin(), names.end(), [](const QString& a, const QString& b) {
        const int order = a.compare(b, Qt::CaseInsensitive);
        return order ? order < 0 : a < b;
    });
    return names;
}

QJsonObject Console::saveScene(const QString& wanted) {
    const QString name = wanted.simplified();
    if (name.isEmpty()) return errorFor(wanted, "no_name");
    if (name.size() > kMaxLabel || QUrl::toPercentEncoding(name, {}, ".").size() > 240) return errorFor(name, "too_long");
    QJsonObject values;
    const auto all = params();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].kind != ParamKind::Extra && values_[i] != all[i].def) values[text(all[i].key)] = toJson(all[i], values_[i]);
    if (!saveState(scenePath(name), values)) return errorFor(name, "cannot_save");
    emit scenesChanged();
    return {};
}

QJsonObject Console::loadScene(const QString& name) {
    const QString path = scenePath(name);
    if (!QFile::exists(path)) return errorFor(name, "unknown_scene");
    const auto saved = readState(path);
    if (!saved) return errorFor(name, "unreadable_scene");
    // Whatever a scene does not mention was at its default when it was saved.
    QJsonObject changes;
    const auto all = params();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i].kind == ParamKind::Extra) continue;
        double value = all[i].def;
        const auto it = saved->find(text(all[i].key));
        if (it != saved->end())
            if (double read = 0; fromJson(all[i], *it, read).isEmpty()) value = read;
        if (value != values_[i]) changes[text(all[i].key)] = toJson(all[i], value);
    }
    // From nobody in particular, so that the window that asked hears about it too.
    return set(changes, 0);
}

QJsonObject Console::deleteScene(const QString& name) {
    if (!QFile::exists(scenePath(name))) return errorFor(name, "unknown_scene");
    if (!QFile::remove(scenePath(name))) return errorFor(name, "cannot_delete");
    if (sceneHotkeys_.erase(name)) {
        saveTimer_.start();
        emit valuesChanged(++revision_, 0, {{kSceneHotkey + name, false}});
    }
    emit scenesChanged();
    return {};
}

void Console::save() {
    saveTimer_.stop();
    if (!saveState(statePath_, nonDefaults())) qWarning() << "could not save" << statePath_;
}

}  // namespace eightbus
