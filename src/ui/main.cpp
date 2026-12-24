#include <QApplication>
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QMenu>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSystemTrayIcon>

#include "ui/desk.hpp"
#include "ui/icons.hpp"

namespace {
constexpr auto service = "io.github.frapperdog.Eightbus";
constexpr auto path = "/Eightbus";
}

// Only Show is exported to the session bus.
class Desktop : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.frapperdog.Eightbus")
public:
    QSystemTrayIcon tray;
    bool quitting = false;
    Q_INVOKABLE bool canHide() const {
        return !quitting && !qApp->isSavingSession() && tray.isVisible()
            && !tray.icon().isNull() && QSystemTrayIcon::isSystemTrayAvailable();
    }
public slots:
    Q_SCRIPTABLE void Show() { emit requested(); }
signals:
    void requested();
};

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("eightbus");
    app.setApplicationVersion(EIGHTBUS_VERSION);
    app.setApplicationDisplayName("Eightbus");
    app.setDesktopFileName("eightbus");

    QMenu menu;
    Desktop desktop;
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.registerObject(path, &desktop, QDBusConnection::ExportScriptableSlots)) {
        auto result = bus.interface()->registerService(service);
        if (result.isValid() && result.value() == QDBusConnectionInterface::ServiceNotRegistered) {
            if (app.arguments().contains("--login")) return 0;
            auto show = QDBusMessage::createMethodCall(service, path, service, "Show");
            if (bus.call(show, QDBus::Block, 2500).type() == QDBusMessage::ReplyMessage) return 0;
        }
    }

    const QIcon icon(":/eightbus/eightbus.svg");
    app.setWindowIcon(icon);
    desktop.tray.setIcon(icon);
    desktop.tray.setToolTip("Eightbus");
    desktop.tray.setContextMenu(&menu);
    QObject::connect(&desktop.tray, &QSystemTrayIcon::activated, &desktop, [&](auto reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) desktop.Show();
    });
    eightbus::Desk desk;
    const auto updateTray = [&] { desktop.tray.setVisible(desk.preferences().value("tray").toBool()); };
    QObject::connect(&desk, &eightbus::Desk::preferencesChanged, &desktop, updateTray);
    updateTray();

    QQmlApplicationEngine engine;
    engine.addImageProvider("appicon", new eightbus::AppIcons);
    engine.rootContext()->setContextProperty("desk", &desk);
    engine.setInitialProperties({{"desktop", QVariant::fromValue(&desktop)}});
    engine.load(QUrl("qrc:/eightbus/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    QObject::connect(&desktop, &Desktop::requested, window, [window] {
        QMetaObject::invokeMethod(window, "presentMixer");
    });
    QObject::connect(window, &QWindow::visibleChanged, &desk, &eightbus::Desk::setMetersActive);
    desk.setMetersActive(window->isVisible());
    auto* toggle = menu.addAction(QString(), window, [&] {
        if (window->isVisible() && window->visibility() != QWindow::Minimized) window->close();
        else desktop.Show();
    });
    menu.addAction(Desktop::tr("Settings…"), window, [window] {
        QMetaObject::invokeMethod(window, "openPreferences");
    });
    menu.addSeparator();
    auto* start = menu.addAction(Desktop::tr("Start mixer"), &desk, &eightbus::Desk::startMixer);
    auto* stop = menu.addAction(Desktop::tr("Stop mixer"), window, [window] {
        QMetaObject::invokeMethod(window, "requestPower", Q_ARG(QVariant, QVariant(false)));
    });
    auto* restart = menu.addAction(Desktop::tr("Restart mixer…"), window, [window] {
        QMetaObject::invokeMethod(window, "requestPower", Q_ARG(QVariant, QVariant(true)));
    });
    menu.addSeparator();
    auto* quit = menu.addAction(Desktop::tr("Quit Eightbus"), &app, [&] {
        desktop.quitting = true;
        app.quit();
    });
    const auto updateMenu = [=, &desk] {
        toggle->setText(window->isVisible() && window->visibility() != QWindow::Minimized
            ? Desktop::tr("Hide window") : Desktop::tr("Show window"));
        start->setVisible(!desk.running() && !desk.restarting());
        stop->setVisible(desk.running() && !desk.restarting());
        restart->setEnabled(desk.running() && !desk.restarting());
        restart->setText(desk.restarting() ? Desktop::tr("Restarting…") : Desktop::tr("Restart mixer…"));
        quit->setEnabled(!desk.restarting());
    };
    QObject::connect(window, &QWindow::visibilityChanged, &menu, updateMenu);
    QObject::connect(&desk, &eightbus::Desk::runningChanged, &menu, updateMenu);
    QObject::connect(&desk, &eightbus::Desk::restartingChanged, &menu, updateMenu);
    updateMenu();

    QDBusServiceWatcher watcher("org.kde.StatusNotifierWatcher", bus,
                                QDBusServiceWatcher::WatchForUnregistration);
    QObject::connect(&watcher, &QDBusServiceWatcher::serviceUnregistered, window, [&] {
        if (!window->isVisible() && !desktop.quitting) desktop.Show();
    });
    return app.exec();
}

#include "main.moc"
