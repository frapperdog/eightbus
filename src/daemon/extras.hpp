// What surrounds the mix: recorder, player, network streams, MIDI control and global hotkeys.
#pragma once
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <map>

#include "daemon/console.hpp"
#include "daemon/hotkeys.hpp"
#include "media/network.hpp"
#include "media/recorder.hpp"

namespace eightbus {

class Extras : public QObject {
    Q_OBJECT
public:
    Extras(Engine& engine, Graph& graph, Console& console);

    // These return an empty object on success, otherwise the error. An empty path makes up a name.
    QJsonObject record(const QString& path);
    void stopRecording();
    QJsonObject play(const QString& path);
    void stopPlaying();
    // The next MIDI control that moves will belong to this value. An empty key gives up.
    QJsonObject learn(const QString& key);
    void configureHotkeys() { hotkeys_.configure(); }

    QJsonObject now() const;

signals:
    void changed(const QJsonObject& now);

private:
    void onValues(const QJsonObject& values);
    void updateNetwork();
    void updateMidi();
    void updateHotkeys(bool asked);
    void readMidi();
    void press(const QString& id);
    void look();
    QString describe(const QString& id) const;

    Console& console_;
    Graph& graph_;
    Recorder recorder_;
    Player player_;
    Network network_;
    Hotkeys hotkeys_;
    QTimer look_, midiTimer_, learnTimer_;
    QString recordFile_, recordProblem_, playFile_, learning_;
    std::multimap<QString, QString> controls_;  // "cc 1 7" to "strip.in1.gain"
    std::map<QString, int> lastValue_;
    QJsonObject last_;
};

}  // namespace eightbus
