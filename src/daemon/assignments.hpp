// Where each application plays: remembered ones for good, others for as long as the application runs.
#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <map>
#include <optional>
#include <set>

#include "daemon/graph.hpp"
#include "daemon/profiles.hpp"

namespace eightbus {

class Assignments : public QObject {
    Q_OBJECT
public:
    Assignments(Graph& graph, QString path);

    ~Assignments() override;
    bool saveFailed() const { return saveFailed_; }
    QJsonObject profile(const QString& key) const { return profiles_.get(key); }
    bool setProfile(const QString& key, const QJsonObject& p);
    bool adjust(const QString& key, const QString& field, QJsonValue value);
    // Sets an app's volume or mute, or both: on all its streams, and as the levels it starts with
    // if those are remembered. Needs the app to play or to have the level remembered.
    QJsonObject setLevels(const QString& key, const QJsonObject& levels);

    // All of these return an empty object on success, otherwise the error.
    // Moves one stream.
    QJsonObject moveStream(uint32_t id, const QString& place);
    // Moves all of an application's streams, now and while it runs. A remembered one is remembered there.
    QJsonObject moveApp(const QString& key, const QString& place);
    // Without a place, remembers where the application plays now. It need not be running if a place is given.
    QJsonObject remember(const QString& key, const QString& place);
    QJsonObject forget(const QString& key);
    // [{app, name, icon, strip, running}]
    QJsonArray saved() const;
    bool remembers(const QString& key) const { return saved_.contains(key); }

    // "v1", "v2" and "v3", or "default" for wherever the desktop sends it.
    static std::optional<int> placeFromText(const QString& text);
    static QString placeToText(int strip);

signals:
    void changed();

private:
    struct Saved {
        QString name, icon;
        int strip = -1;
    };
    struct Visit {
        int strip = -1;
        std::set<uint64_t> clients;  // the connections it had when it was moved
    };
    void load();
    bool save() const;
    std::optional<int> home(const App& app);

    Graph& graph_;
    QString path_;
    Profiles profiles_;
    QTimer saveLevels_;
    bool saveFailed_ = false;
    std::map<QString, Saved> saved_;
    std::map<QString, Visit> visits_;
};

}  // namespace eightbus
