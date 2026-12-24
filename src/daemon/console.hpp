// The mixer's live values: checks changes, applies them, saves them and announces them.
#pragma once
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <map>
#include <set>
#include <vector>

#include "daemon/graph.hpp"
#include "engine/engine.hpp"

namespace eightbus {

class Console : public QObject {
    Q_OBJECT
public:
    Console(Engine& engine, Graph& graph, QString statePath, QString scenesPath);

    // Applies all values or none. Returns an empty object on success, otherwise the error.
    QJsonObject set(const QJsonObject& values, int origin);
    QJsonObject get(const QStringList& patterns) const;
    QJsonObject status() const;
    int revision() const { return revision_; }
    double number(const std::string& key) const;
    QString word(const QString& key) const { return texts_.at(key); }
    const std::map<QString, QString>& texts() const { return texts_; }
    // Switches something on or off. Returns an error for anything that is not a switch.
    QJsonObject toggle(const QString& key, int origin);

    // Scenes hold everything about the mix, but no devices, names or extras.
    QStringList scenes() const;
    const std::set<QString>& sceneHotkeys() const { return sceneHotkeys_; }
    QJsonObject saveScene(const QString& name);
    QJsonObject loadScene(const QString& name);
    QJsonObject deleteScene(const QString& name);
    void save();

signals:
    void valuesChanged(int revision, int origin, const QJsonObject& values);
    void scenesChanged();

private:
    void load();
    void apply();
    QJsonObject nonDefaults() const;
    QString scenePath(const QString& name) const;

    Engine& engine_;
    Graph& graph_;
    QString statePath_, scenesPath_;
    std::vector<double> values_;
    std::map<QString, QString> texts_;  // values that are words, such as device names
    std::set<QString> sceneHotkeys_;
    int revision_ = 0;
    QTimer saveTimer_, flushTimer_;
};

}  // namespace eightbus
