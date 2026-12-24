// The saved mixer and scenes: {"schema":1,"values":{key:value}}.
#pragma once
#include <QJsonObject>
#include <QString>
#include <optional>

namespace eightbus {

inline constexpr int kStateSchema = 1;

struct LoadResult {
    QJsonObject values;
    QString setAside;  // where an unreadable file was moved to, empty if none
};

// Nothing when the file is missing, damaged or from another schema.
std::optional<QJsonObject> readState(const QString& path);
LoadResult loadState(const QString& path);
bool saveState(const QString& path, const QJsonObject& values);

}  // namespace eightbus
