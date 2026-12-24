// Works out which application a stream belongs to, in a way that still holds after both are restarted.
#pragma once
#include <QMap>
#include <QString>
#include <QStringList>
#include <functional>

namespace eightbus {

struct AppIdentity {
    QString key;   // stable and lower case, for example "spotify"
    QString name;  // what to call it on screen
    QString icon;  // an icon name from the desktop's theme, or empty
};

// One process, as /proc describes it.
struct ProcessInfo {
    int parent = 0;
    QString program;  // the file name of the running program
    QStringList arguments;
    QString cgroup = {};
    QString steamGame = {};  // its number, for a game started by Steam
};
using ProcessReader = std::function<ProcessInfo(int pid)>;
ProcessInfo readProcess(int pid);

// Takes the properties of a playback stream.
AppIdentity identify(const QMap<QString, QString>& props, const ProcessReader& process = readProcess);
// The application in a systemd unit such as app-dev.vencord.Vesktop@1f2e.service, or nothing.
QString appFromCgroup(const QString& cgroup);

}  // namespace eightbus
