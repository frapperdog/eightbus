#include "daemon/state.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace eightbus {

std::optional<QJsonObject> readState(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    if (root["schema"].toInt() != kStateSchema || !root["values"].isObject()) return std::nullopt;
    return root["values"].toObject();
}

LoadResult loadState(const QString& path) {
    if (!QFile::exists(path)) return {};
    if (const auto values = readState(path)) return {*values, {}};
    const QString base = path + ".unreadable-" + QDateTime::currentDateTimeUtc().toString("yyyyMMddThhmmss");
    QString aside = base;
    for (int n = 2; QFile::exists(aside); ++n) aside = base + "-" + QString::number(n);
    QFile::rename(path, aside);
    return {{}, aside};
}

bool saveState(const QString& path, const QJsonObject& values) {
    if (!QDir().mkpath(QFileInfo(path).path())) return false;
    // QSaveFile writes a temporary file and renames it, so a crash cannot leave half a file.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(QJsonDocument(QJsonObject{{"schema", kStateSchema}, {"values", values}}).toJson());
    return file.commit();
}

}  // namespace eightbus
