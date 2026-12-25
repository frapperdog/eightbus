#pragma once
#include <QJsonObject>
#include <QRegularExpression>
#include "daemon/state.hpp"

namespace eightbus {

// A missing volume or mute means leave that property under desktop control.
// App keys remain stable when display names and icons change.
class Profiles {
    QString path_;
    QJsonObject entries_;
    bool dirty_ = false;
public:
    static bool valid(const QJsonObject& p) {
        static const QRegularExpression icon(QStringLiteral("\\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,95}\\z"));
        for (auto i = p.begin(); i != p.end(); ++i) {
            const auto v = i.value();
            if (i.key() == "label" && v.isString() && v.toString().size() <= 48) continue;
            if (i.key() == "icon" && v.isString() && icon.match(v.toString()).hasMatch()) continue;
            if (i.key() == "volume" && v.isDouble() && v.toDouble() >= 0 && v.toDouble() <= 100) continue;
            if (i.key() == "mute" && v.isBool()) continue;
            return false;
        }
        return true;
    }
    explicit Profiles(const QString& path) : path_(path) {
        const auto saved = loadState(path).values;
        for (auto it = saved.begin(); it != saved.end(); ++it)
            if (it->isObject() && valid(it->toObject())) entries_[it.key()] = it.value();
    }
    QJsonObject get(const QString& app) const { return entries_.value(app).toObject(); }
    bool replace(const QString& app, const QJsonObject& p) {
        if (app.isEmpty() || app.size() > 128 || !valid(p)) return false;
        if (!entries_.contains(app) && entries_.size() >= 500 && !p.isEmpty()) return false;
        auto next = entries_;
        if (p.isEmpty()) next.remove(app);
        else next[app] = p;
        if (!saveState(path_, next)) return false;
        entries_ = next;
        dirty_ = false;
        return true;
    }
    bool adjust(const QString& app, const QString& field, QJsonValue value) {
        auto profile = get(app);
        if ((field != "volume" && field != "mute") || !profile.contains(field)) return false;
        profile[field] = value;
        if (!valid(profile)) return false;
        entries_[app] = profile;
        dirty_ = true;
        return true;
    }
    bool flush() {
        if (!dirty_) return true;
        if (!saveState(path_, entries_)) return false;
        dirty_ = false;
        return true;
    }
};

}  // namespace eightbus
