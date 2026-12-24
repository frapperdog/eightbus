#pragma once
#include <QDir>
#include <QStandardPaths>
#include <QString>

namespace eightbus {

inline QString envOr(const char* name, const QString& fallback) {
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? fallback : value;
}
// Empty when there is no user session to talk to.
inline QString runtimeDir() {
    const QString base = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return base.isEmpty() ? QString() : base + "/eightbus";
}
inline QString socketPath() { return runtimeDir() + "/control.sock"; }
inline QString statePath() { return envOr("XDG_STATE_HOME", QDir::homePath() + "/.local/state") + "/eightbus/state.json"; }
inline QString assignmentsPath() { return envOr("XDG_STATE_HOME", QDir::homePath() + "/.local/state") + "/eightbus/apps.json"; }
inline QString scenesPath() { return envOr("XDG_CONFIG_HOME", QDir::homePath() + "/.config") + "/eightbus/scenes"; }
// Where recordings go unless told otherwise.
inline QString recordingsPath() { return QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + "/Eightbus"; }

}  // namespace eightbus
