// Finds the real icon of an app: the one its stream names, or the one its menu entry has.
#pragma once
#include <QQuickImageProvider>
#include <QString>

namespace eightbus {

// The address of the app's icon for an Image, or nothing when this computer has none for it.
QString appIconSource(const QString& icon, const QString& app, const QString& name);

// Serves image://appicon/<theme name or file>.
class AppIcons : public QQuickImageProvider {
public:
    AppIcons() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}
    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requested) override;
};

}  // namespace eightbus
