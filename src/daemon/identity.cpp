#include "daemon/identity.hpp"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace eightbus {
namespace {

// Programs that run other programs, so their own name says nothing about the application.
bool isRunner(const QString& binary) {
    static const QRegularExpression pattern("^(electron[\\d.]*|python[\\d.]*|java|node|bwrap|wine\\S*|pw-cat|pw-play|paplay|pacat|gst-launch\\S*)$");
    return pattern.match(binary).hasMatch();
}

QString tidy(QString text) {
    text = text.simplified().toLower();
    for (const char* end : {".bin", "-bin"})
        if (text.endsWith(end) && text.size() > 4) text.chop(4);
    return text.left(128);
}

// Electron apps share one program. The app's folder or its settings folder tells them apart.
QString electronApp(int pid, const QString& binary, const ProcessReader& process) {
    for (int step = 0; step < 4 && pid > 1; ++step) {
        const ProcessInfo info = process(pid);
        // A sandboxed app reports a number from inside its sandbox, which belongs to something else here.
        if (tidy(info.program) != binary) return {};
        for (const QString& argument : info.arguments) {
            if (argument.endsWith(".asar")) {
                QString folder = QFileInfo(argument).path();
                if (folder.endsWith("/resources")) folder.chop(10);
                return QFileInfo(folder).fileName();
            }
            if (argument.startsWith("--user-data-dir=")) return QFileInfo(argument.mid(16)).fileName();
        }
        pid = info.parent;
    }
    return {};
}

}  // namespace

QString appFromCgroup(const QString& cgroup) {
    static const QRegularExpression pattern("/app-([^/]+)\\.(scope|service)\\s*$");
    const auto match = pattern.match(cgroup);
    if (!match.hasMatch()) return {};
    QString unit = match.captured(1);
    if (match.captured(2) == "service") unit = unit.section('@', 0, 0);
    else unit.remove(QRegularExpression("-\\d+$"));
    // A dash inside the name is written \x2d, so the last plain dash ends the launcher's name.
    QString app = unit.section('-', -1);
    static const QRegularExpression escaped("\\\\x([0-9a-f]{2})");
    for (auto hit = escaped.match(app); hit.hasMatch(); hit = escaped.match(app))
        app.replace(hit.capturedStart(), 4, QChar(hit.captured(1).toInt(nullptr, 16)));
    return app;
}

ProcessInfo readProcess(int pid) {
    const QString base = "/proc/" + QString::number(pid);
    const auto read = [&](const char* name) {
        QFile file(base + name);
        return file.open(QIODevice::ReadOnly) ? file.read(64 * 1024) : QByteArray();
    };
    ProcessInfo info;
    info.program = QFileInfo(QFile::symLinkTarget(base + "/exe")).fileName();
    for (const QByteArray& argument : read("/cmdline").split('\0'))
        if (!argument.isEmpty()) info.arguments << QString::fromUtf8(argument);
    info.cgroup = QString::fromUtf8(read("/cgroup")).trimmed();
    for (const QByteArray& variable : read("/environ").split('\0'))
        if (variable.startsWith("SteamAppId=")) info.steamGame = QString::fromLatin1(variable.mid(11));
    // The program's name is in brackets and may hold anything, so count from the last bracket.
    const QByteArray stat = read("/stat");
    info.parent = stat.mid(stat.lastIndexOf(')') + 2).split(' ').value(1).toInt();
    return info;
}

AppIdentity identify(const QMap<QString, QString>& props, const ProcessReader& process) {
    const QString binary = tidy(props["application.process.binary"].section('/', -1));
    QString shown = props["application.name"].simplified();
    for (const char* other : {"node.description", "node.name"})
        if (shown.isEmpty()) shown = props[other].simplified();

    QString app = props["pipewire.access.portal.app_id"].simplified();
    if (app.isEmpty() && !binary.isEmpty() && !isRunner(binary)) app = binary;
    if (app.isEmpty() && binary.startsWith("electron")) {
        const int pid = props["application.process.id"].toInt();
        app = electronApp(pid, binary, process);
        if (app.isEmpty() && pid > 1)
            if (const ProcessInfo info = process(pid); tidy(info.program) == binary) app = appFromCgroup(info.cgroup);
    }
    AppIdentity result;
    result.key = tidy(app.isEmpty() ? shown : app);
    result.icon = props["application.icon-name"].simplified();
    // Every app built on Chromium calls itself that, unless its makers changed it.
    const bool borrowed = shown.startsWith("Chromium", Qt::CaseInsensitive) && !result.key.contains("chrom");
    result.name = borrowed && !app.isEmpty() ? app.section('.', -1) : shown.isEmpty() ? result.key : shown;
    if (borrowed && !result.name.isEmpty()) result.name[0] = result.name[0].toUpper();
    if (borrowed && result.icon.startsWith("chromium")) result.icon.clear();
    // Games name no icon of their own, but Steam has one for each.
    if (const int pid = props["application.process.id"].toInt(); result.icon.isEmpty() && pid > 1 && !binary.isEmpty())
        if (const ProcessInfo info = process(pid); tidy(info.program) == binary && info.steamGame.toUInt() > 0)
            result.icon = "steam_icon_" + info.steamGame;
    return result;
}

}  // namespace eightbus
