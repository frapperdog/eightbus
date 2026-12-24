// Saves pictures of the window for review. Usage: shot <file.png> [width height] [delay in ms]
// A fifth argument opens sound settings first, for example strip.in1, and a sixth picks the page.
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QTimer>

#include "ui/desk.hpp"

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    eightbus::Desk desk;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("desk", &desk);
    engine.load(QUrl("qrc:/eightbus/Main.qml"));
    if (engine.rootObjects().isEmpty() || argc < 2) return 1;
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (argc > 3) window->resize(atoi(argv[2]), atoi(argv[3]));
    if (argc > 5) {
        window->setProperty("selected", QString(argv[5]));
        if (argc > 6)
            QTimer::singleShot(300, [&] { window->findChild<QObject*>("sound")->setProperty("page", atoi(argv[6])); });
    }
    QTimer::singleShot(argc > 4 ? atoi(argv[4]) : 1500, [&] { app.exit(window->grabWindow().save(argv[1]) ? 0 : 1); });
    return app.exec();
}
