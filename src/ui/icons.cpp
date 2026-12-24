#include "ui/icons.hpp"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QIcon>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

namespace eightbus {
namespace {

constexpr qint64 kRescanMs = 30000;

// Folders that hold menu entries and icons. Flatpak's are not always in the session's list.
QStringList dataFolders() {
    QStringList list = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString& more : {QDir::homePath() + "/.local/share/flatpak/exports/share", QString("/var/lib/flatpak/exports/share"),
                                QString("/var/lib/snapd/desktop")})
        if (!list.contains(more) && QDir(more).exists()) list << more;
    return list;
}

void useAllIconFolders() {
    static const bool done = [] {
        QStringList paths = QIcon::themeSearchPaths(), plain = QIcon::fallbackSearchPaths();
        for (const QString& folder : dataFolders()) {
            if (!paths.contains(folder + "/icons")) paths << folder + "/icons";
            if (!plain.contains(folder + "/pixmaps")) plain << folder + "/pixmaps";
        }
        // Every app installs its icon in hicolor. Without a desktop to choose a theme, Qt uses none at all.
        if (QIcon::themeName().isEmpty()) QIcon::setThemeName("hicolor");
        if (QIcon::fallbackThemeName().isEmpty()) QIcon::setFallbackThemeName("hicolor");
        QIcon::setThemeSearchPaths(paths);
        QIcon::setFallbackSearchPaths(plain);
        return true;
    }();
    Q_UNUSED(done)
}

struct Entry {
    QString id, name, windowClass, program, icon;
};

Entry readEntry(const QString& path, const QString& folder) {
    Entry entry;
    entry.id = QString(path.mid(folder.size() + 1).chopped(8)).replace('/', '-').toLower();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return entry;
    bool inside = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith('[')) {
            if (inside) break;
            inside = line == "[Desktop Entry]";
        } else if (inside) {
            const QString key = line.section('=', 0, 0).trimmed(), value = line.section('=', 1).trimmed();
            if (key == "Name") entry.name = value.toLower();
            else if (key == "StartupWMClass") entry.windowClass = value.toLower();
            else if (key == "Icon") entry.icon = value;
            else if (key == "Exec") {
                // The program, past "env NAME=value".
                for (QString word : value.split(' ', Qt::SkipEmptyParts)) {
                    word.remove('"');
                    if (word == "env" || word.endsWith("/env") || word.contains('=')) continue;
                    entry.program = word.section('/', -1).toLower();
                    break;
                }
            }
        }
    }
    return entry;
}

QList<Entry> readEntries() {
    QList<Entry> list;
    for (const QString& data : dataFolders()) {
        const QString folder = data + "/applications";
        QDirIterator files(folder, {"*.desktop"}, QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            Entry entry = readEntry(files.next(), folder);
            if (!entry.icon.isEmpty()) list << entry;
        }
    }
    return list;
}

QString iconOfEntry(const QList<Entry>& entries, const QString& app, const QString& name) {
    // Launchers of other programs match too loosely by their own name.
    static const QStringList launchers{"flatpak", "steam", "sh", "bash", "python", "python3", "electron", "gtk-launch", "xdg-open"};
    const auto find = [&](auto matches) {
        for (const Entry& entry : entries)
            if (matches(entry)) return entry.icon;
        return QString();
    };
    QString icon;
    if (!app.isEmpty()) {
        icon = find([&](const Entry& e) { return e.id == app; });
        if (icon.isEmpty()) icon = find([&](const Entry& e) { return e.windowClass == app; });
        if (icon.isEmpty()) icon = find([&](const Entry& e) { return e.program == app && !(launchers.contains(app) && e.id != app); });
        if (icon.isEmpty()) icon = find([&](const Entry& e) { return e.id.section('.', -1) == app; });
    }
    if (icon.isEmpty() && !name.isEmpty()) icon = find([&](const Entry& e) { return e.name == name || e.windowClass == name; });
    return icon;
}

// Steam keeps a small picture of every game, also when the game has no menu entry.
QString steamPicture(const QString& icon) {
    static const QRegularExpression pattern("^steam_icon_(\\d+)$");
    const auto match = pattern.match(icon);
    if (!match.hasMatch()) return {};
    for (const char* root : {"/.local/share/Steam", "/.steam/steam", "/.var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
        const QString cache = QDir::homePath() + root + "/appcache/librarycache/";
        const QString old = cache + match.captured(1) + "_icon.jpg";
        if (QFile::exists(old)) return old;
        static const QRegularExpression hashed("^[0-9a-f]{40}\\.jpg$");
        for (const QString& file : QDir(cache + match.captured(1)).entryList({"*.jpg"}, QDir::Files))
            if (hashed.match(file).hasMatch()) return cache + match.captured(1) + "/" + file;
    }
    return {};
}

bool usable(const QString& icon) {
    if (icon.isEmpty()) return false;
    if (icon.startsWith('/')) return QFile::exists(icon);
    return QIcon::hasThemeIcon(icon);
}

QString findIcon(const QString& icon, const QString& app, const QString& name) {
    static QList<Entry> entries;
    static QElapsedTimer age;
    // A stream may only name an icon of the theme, not any file it likes.
    if (!icon.contains('/') && usable(icon)) return icon;
    if (const QString picture = steamPicture(icon); !picture.isEmpty()) return picture;
    for (bool fresh : {false, true}) {
        if (fresh || !age.isValid()) {
            if (age.isValid() && age.elapsed() < kRescanMs) break;
            entries = readEntries();
            age.start();
        }
        if (const QString found = iconOfEntry(entries, app, name.toLower()); usable(found)) return found;
    }
    for (const QString& guess : {app, app.section('.', -1), name.toLower().replace(' ', '-')})
        if (!guess.contains('/') && usable(guess)) return guess;
    return {};
}

}  // namespace

QString appIconSource(const QString& icon, const QString& app, const QString& name) {
    static QHash<QString, QString> known;
    useAllIconFolders();
    const QString question = icon + '\n' + app + '\n' + name;
    if (const auto it = known.constFind(question); it != known.constEnd()) return *it;
    const QString found = findIcon(icon, app, name);
    if (found.isEmpty()) return {};  // ask again later: it may be installed meanwhile
    return known[question] = "image://appicon/" + QString::fromLatin1(QUrl::toPercentEncoding(found));
}

QPixmap AppIcons::requestPixmap(const QString& id, QSize* size, const QSize& requested) {
    const QString name = QUrl::fromPercentEncoding(id.toUtf8());
    const QSize wanted = requested.isValid() && !requested.isEmpty() ? requested : QSize(64, 64);
    const QIcon icon = name.startsWith('/') ? QIcon(name) : QIcon::fromTheme(name);
    const QPixmap picture = icon.pixmap(wanted, 1.0);
    if (size) *size = picture.size();
    return picture;
}

}  // namespace eightbus
