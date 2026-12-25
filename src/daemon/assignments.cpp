#include "daemon/assignments.hpp"

#include <QDebug>
#include <QFileInfo>
#include <algorithm>

#include "daemon/state.hpp"

namespace eightbus {
namespace {
constexpr std::size_t kMostSaved = 500;
constexpr int kLongestKey = 128;
QJsonObject problem(const char* code, const QString& app) { return {{"code", code}, {"key", app}}; }
}  // namespace

std::optional<int> Assignments::placeFromText(const QString& text) {
    if (text == "default") return -1;
    const auto strip = stripIndex(text.toStdString());
    return strip && *strip >= kPhysicalStrips ? strip : std::nullopt;
}

QString Assignments::placeToText(int strip) { return strip < 0 ? QString("default") : QString::fromLatin1(kStripNames[strip].data()); }

Assignments::Assignments(Graph& graph, QString path) : graph_(graph), path_(std::move(path)),
    profiles_(QFileInfo(path_).absolutePath() + "/app-profiles.json") {
    graph_.setProfileLookup([this](const QString& key) { return profiles_.get(key); });
    saveLevels_.setSingleShot(true);
    connect(&saveLevels_, &QTimer::timeout, this, [this] {
        const bool failed = !profiles_.flush();
        if (failed) {
            if (!saveFailed_) qWarning() << "Could not save app levels, retrying in 5 seconds";
            saveLevels_.start(5000);
        }
        saveFailed_ = failed;
        emit changed();
    });
    load();
    graph_.setHome([this](const App& app) { return home(app); });
}

Assignments::~Assignments() {
    graph_.setProfileLookup({});
    graph_.setHome({});
    if (!profiles_.flush()) qWarning() << "Could not save app levels";
}

bool Assignments::setProfile(const QString& key, const QJsonObject& p) {
    if (!profiles_.replace(key, p)) return false;
    // replace writes all entries, including any changes waiting for a retry.
    saveLevels_.stop();
    saveFailed_ = false;
    emit changed();
    return true;
}

bool Assignments::adjust(const QString& key, const QString& field, QJsonValue value) {
    if (!profiles_.adjust(key, field, value)) return false;
    if (!saveFailed_) saveLevels_.start(300);
    return true;
}

QJsonObject Assignments::setLevels(const QString& key, const QJsonObject& levels) {
    if (levels.isEmpty()) return problem("wrong_type", key);
    for (auto it = levels.begin(); it != levels.end(); ++it)
        if ((it.key() != "volume" && it.key() != "mute") || !Profiles::valid({{it.key(), it.value()}})) return problem("wrong_type", it.key());
    std::vector<App> streams;
    for (const App& app : graph_.apps())
        if (app.key == key) streams.push_back(app);
    const QJsonObject saved = profile(key);
    const QStringList fields = levels.keys();
    const bool remembered = std::any_of(fields.begin(), fields.end(), [&](const QString& field) { return saved.contains(field); });
    if (key.isEmpty() || (streams.empty() && !remembered)) return problem("unknown_app", key);
    double loudest = 0;
    for (const App& app : streams) loudest = std::max(loudest, app.volume);
    for (const App& app : streams) {
        // Streams keep their proportions, as with the slider in the window.
        if (levels.contains("volume")) graph_.setAppVolume(app.id, levels["volume"].toDouble() / 100 * (loudest > 0 ? app.volume / loudest : 1));
        if (levels.contains("mute")) graph_.setAppMute(app.id, levels["mute"].toBool());
    }
    for (auto it = levels.begin(); it != levels.end(); ++it) adjust(key, it.key(), it.value());
    return {};
}

void Assignments::load() {
    const LoadResult loaded = loadState(path_);
    if (!loaded.setAside.isEmpty()) qWarning() << "saved app assignments were unreadable, moved to" << loaded.setAside;
    for (auto it = loaded.values.begin(); it != loaded.values.end(); ++it) {
        const QJsonObject item = it->toObject();
        const auto strip = placeFromText(item["strip"].toString());
        if (it.key().isEmpty() || it.key().size() > kLongestKey || !strip) {
            qWarning() << "ignored saved app" << it.key();
            continue;
        }
        saved_[it.key()] = {item["name"].toString(it.key()), item["icon"].toString(), *strip};
    }
}

bool Assignments::save() const {
    QJsonObject values;
    for (const auto& [key, app] : saved_) values[key] = QJsonObject{{"name", app.name}, {"icon", app.icon}, {"strip", placeToText(app.strip)}};
    const bool ok = saveState(path_, values);
    if (!ok) qWarning() << "could not save" << path_;
    return ok;
}

std::optional<int> Assignments::home(const App& app) {
    if (const auto it = saved_.find(app.key); it != saved_.end()) {
        // It may have been saved by hand, before it ever ran.
        Saved& saved = it->second;
        const bool named = saved.name == app.key && app.name != app.key, drawn = saved.icon.isEmpty() && !app.icon.isEmpty();
        if (named) saved.name = app.name;
        if (drawn) saved.icon = app.icon;
        if (named || drawn) {
            save();
            emit changed();
        }
        return saved.strip;
    }
    if (const auto it = visits_.find(app.key); it != visits_.end()) {
        std::erase_if(it->second.clients, [this](uint64_t serial) { return !graph_.hasClient(serial); });
        if (!it->second.clients.empty()) return it->second.strip;
        visits_.erase(it);  // it was closed since, and nobody asked to remember it
    }
    return std::nullopt;
}

QJsonObject Assignments::moveStream(uint32_t id, const QString& place) {
    const auto strip = placeFromText(place);
    if (!strip) return problem("unknown_strip", place);
    if (!graph_.hasApp(id)) return problem("unknown_app", QString::number(id));
    if (!graph_.moveApp(id, *strip)) return problem("cannot_move", QString::number(id));
    return {};
}

QJsonObject Assignments::moveApp(const QString& key, const QString& place) {
    const auto strip = placeFromText(place);
    if (!strip) return problem("unknown_strip", place);
    std::set<uint64_t> clients;
    std::vector<uint32_t> movable;
    for (const App& app : graph_.apps()) {
        if (app.key != key) continue;
        if (app.movable) movable.push_back(app.id);
        clients.insert(app.client);
    }
    if (clients.empty()) return problem("unknown_app", key);
    if (movable.empty()) return problem("cannot_move", key);
    // Save first. A failed save must not change live routes; remember() moves them once.
    if (saved_.contains(key)) return remember(key, place);
    for (uint32_t id : movable) graph_.moveApp(id, *strip);
    visits_[key] = {*strip, clients};
    return {};
}

QJsonObject Assignments::remember(const QString& key, const QString& place) {
    if (key.isEmpty() || key.size() > kLongestKey) return problem("unknown_app", key);
    std::optional<int> strip;
    if (!place.isEmpty()) strip = placeFromText(place);
    if (!place.isEmpty() && !strip) return problem("unknown_strip", place);
    const auto before = saved_.find(key);
    Saved next = before == saved_.end() ? Saved{key, {}, -1} : before->second;
    bool running = false;
    for (const App& app : graph_.apps()) {
        if (app.key != key) continue;
        running = true;
        next.name = app.name;
        if (!app.icon.isEmpty()) next.icon = app.icon;
        if (!place.isEmpty()) continue;
        if (strip && *strip != app.strip) return problem("several_places", key);
        strip = app.strip;
    }
    if (!strip) return problem("unknown_app", key);
    if (before == saved_.end() && saved_.size() >= kMostSaved) return problem("too_many", key);
    next.strip = *strip;
    const auto undo = saved_;
    saved_[key] = next;
    if (!save()) {
        saved_ = undo;
        return problem("cannot_save", key);
    }
    visits_.erase(key);
    if (running && !place.isEmpty())
        for (const App& app : graph_.apps())
            if (app.key == key) graph_.moveApp(app.id, *strip);
    emit changed();
    return {};
}

QJsonObject Assignments::forget(const QString& key) {
    const auto it = saved_.find(key);
    if (it == saved_.end()) return problem("unknown_app", key);
    const auto undo = saved_;
    // It stays where it is until it is closed.
    Visit visit{it->second.strip, {}};
    for (const App& app : graph_.apps())
        if (app.key == key) visit.clients.insert(app.client);
    saved_.erase(it);
    if (!save()) {
        saved_ = undo;
        return problem("cannot_save", key);
    }
    if (!visit.clients.empty()) visits_[key] = visit;
    emit changed();
    return {};
}

QJsonArray Assignments::saved() const {
    std::set<QString> running;
    for (const App& app : graph_.apps()) running.insert(app.key);
    QJsonArray list;
    for (const auto& [key, app] : saved_)
        list.append(QJsonObject{{"app", key}, {"profile", profile(key)}, {"name", app.name}, {"icon", app.icon}, {"strip", placeToText(app.strip)}, {"running", running.contains(key)}});
    return list;
}

}  // namespace eightbus
