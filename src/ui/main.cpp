#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>

#include "ui/desk.hpp"

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("eightbus");
    app.setApplicationVersion(EIGHTBUS_VERSION);
    app.setApplicationDisplayName("Eightbus");
    app.setDesktopFileName("eightbus");
    app.setWindowIcon(QIcon::fromTheme("eightbus"));
    eightbus::Desk desk;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("desk", &desk);
    engine.load(QUrl("qrc:/eightbus/Main.qml"));
    return engine.rootObjects().isEmpty() ? 1 : app.exec();
}
