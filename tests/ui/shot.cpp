// Saves pictures of the window for review. Usage: shot <file.png> [width height] [delay in ms]
// A fifth argument opens sound settings first, for example strip.in1, and a sixth picks the page.
// Everything after that runs in the Apps panel, for example "grouped = true".
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QTimer>

#include "ui/desk.hpp"
#include "ui/icons.hpp"

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    eightbus::Desk desk;
    QQmlApplicationEngine engine;
    engine.addImageProvider("appicon", new eightbus::AppIcons);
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
    if (argc > 7)
        QTimer::singleShot(800, [&] {
            auto* panel = window->findChild<QObject*>("appPanel");
            for (int i = 7; i < argc; ++i) {
                QQmlExpression line(qmlContext(panel), panel, argv[i]);
                line.evaluate();
                if (line.hasError()) qWarning() << line.error().toString();
            }
        });
    QTimer::singleShot(argc > 4 ? atoi(argv[4]) : 1500, [&] { app.exit(window->grabWindow().save(argv[1]) ? 0 : 1); });
    return app.exec();
}
