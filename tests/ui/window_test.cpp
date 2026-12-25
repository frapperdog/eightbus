// Drives the real window with a keyboard and mouse against a running mixer in a private session.
// Started by tests/integration/window.py.
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QtTest>
#include <private/qwindow_p.h>

#include "protocol/paths.hpp"
#include "ui/desk.hpp"
#include "ui/icons.hpp"

// A second program connected to the mixer, written without any of the window's code.
class Other {
public:
    Other() {
        socket_.connectToServer(eightbus::socketPath());
        socket_.waitForConnected();
        ask({{"op", "hello"}, {"protocol", 1}});
        ask({{"op", "subscribe"}, {"topics", QJsonArray{"changes"}}});
    }
    QJsonObject ask(const QJsonObject& m) {
        write(m);
        for (;;)
            if (auto reply = next(); reply.isEmpty() || !reply.contains("event")) return reply;
    }
    void write(const QJsonObject& m) {
        socket_.write(QJsonDocument(m).toJson(QJsonDocument::Compact) + '\n');
        socket_.flush();
    }
    QJsonObject next() {
        if (!QTest::qWaitFor([this] { return socket_.canReadLine(); }, 2000)) return {};
        return QJsonDocument::fromJson(socket_.readLine()).object();
    }
    QJsonValue get(const QString& key) { return ask({{"op", "get"}, {"keys", QJsonArray{key}}})["values"].toObject()[key]; }
    void clear() { while (socket_.canReadLine()) socket_.readLine(); }

private:
    QLocalSocket socket_;
};

class WindowTest : public QObject {
    Q_OBJECT
public:
    Q_INVOKABLE bool canHide() const { return true; }
private:
    eightbus::Desk desk_;
    QQmlApplicationEngine engine_;
    QQuickWindow* window_ = nullptr;
    std::unique_ptr<Other> other_;

    static QQuickItem* find(QQuickItem* root, const QString& name) {
        if (root->objectName() == name) return root;
        for (auto* child : root->childItems())
            if (auto* hit = find(child, name)) return hit;
        return nullptr;
    }
    QQuickItem* item(const QString& name) { return find(window_->contentItem(), name); }
    QQuickItem* fader(int strip) { return item("strip" + QString::number(strip))->property("fader").value<QQuickItem*>(); }
    QPoint centre(QQuickItem* i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); }
    void expose(bool on) {
        QWindowPrivate::get(window_)->exposed = on;
        QExposeEvent event(on ? QRegion(QRect({}, window_->size())) : QRegion());
        QCoreApplication::sendEvent(window_, &event);
    }
    QVariant value(const char* key) { return desk_.values()->value(key); }

private slots:
    void initTestCase() {
        engine_.addImageProvider("appicon", new eightbus::AppIcons);
        engine_.rootContext()->setContextProperty("desk", &desk_);
        engine_.load(QUrl("qrc:/eightbus/Main.qml"));
        QVERIFY(!engine_.rootObjects().isEmpty());
        window_ = qobject_cast<QQuickWindow*>(engine_.rootObjects().first());
        desk_.trackWindow(window_);
        window_->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window_));
    }

    void closeToTrayRestoresTheSameWindow() {
        window_->setProperty("desktop", QVariant::fromValue(static_cast<QObject*>(this)));
        const auto size = window_->size();
        QVERIFY(!window_->close());
        QVERIFY(!window_->isVisible());
        QVERIFY(QMetaObject::invokeMethod(window_, "presentMixer"));
        QTRY_VERIFY(window_->isVisible());
        QCOMPARE(window_->size(), size);
        window_->setProperty("desktop", QVariant::fromValue(static_cast<QObject*>(nullptr)));
    }

    void startsTheMixerFromTheButton() {
        QVERIFY(!desk_.running());
        QTest::mouseClick(window_, Qt::LeftButton, {}, centre(item("power")));
        QTRY_VERIFY_WITH_TIMEOUT(desk_.running() && desk_.audio(), 8000);
        QTRY_COMPARE(desk_.outputs().size(), 1);
        other_ = std::make_unique<Other>();
    }

    void metersPauseWhenMinimizedAndResumeOnRestore() {
        const auto initial = desk_.meterTick();
        QTRY_VERIFY(desk_.meterTick() > initial);
        window_->showMinimized();
        QTRY_COMPARE(window_->visibility(), QWindow::Minimized);
        const auto paused = desk_.meterTick();
        QTest::qWait(200);
        QCOMPARE(desk_.meterTick(), paused);
        window_->showNormal();
        window_->requestActivate();
        QTRY_VERIFY(desk_.meterTick() > paused);
    }

    void metersPauseWhenNothingIsShown() {
        const auto initial = desk_.meterTick();
        QTRY_VERIFY(desk_.meterTick() > initial);
        // What Wayland reports for a minimised window: still visible, but not exposed.
        expose(false);
        QVERIFY(window_->isVisible() && window_->visibility() != QWindow::Minimized);
        const auto paused = desk_.meterTick();
        QTest::qWait(200);
        QCOMPARE(desk_.meterTick(), paused);
        expose(true);
        QTRY_VERIFY(desk_.meterTick() > paused);
    }

    void choosesTheBufferSize() {
        QVERIFY(QMetaObject::invokeMethod(window_, "openPreferences"));
        auto* settings = window_->findChild<QQuickWindow*>("preferences");
        QVERIFY(settings);
        settings->setProperty("page", 3);
        const auto choose = [&](int frames) {
            auto* key = find(settings->contentItem(), "buffer" + QString::number(frames));
            QTRY_VERIFY(key && key->isEnabled());
            QTest::mouseClick(settings, Qt::LeftButton, {}, centre(key));
            QTRY_VERIFY(key->property("on").toBool());
            QCOMPARE(other_->ask({{"op", "buffer"}})["buffer"].toObject()["requested"].toInt(), frames);
        };
        QTRY_VERIFY(settings->isVisible());
        choose(128);
        if (qEnvironmentVariableIsSet("EIGHTBUS_SHOT")) settings->grabWindow().save(qEnvironmentVariable("EIGHTBUS_SHOT"));
        choose(256);
        settings->close();
        window_->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window_));
    }

    void everythingIsReachableByTabAndOnScreen() {
        QCOMPARE(window_->size(), QSize(1280, 720));
        QSet<QQuickItem*> seen;
        QTest::keyClick(window_, Qt::Key_Tab);
        QQuickItem* first = window_->activeFocusItem();
        do {
            auto* now = window_->activeFocusItem();
            QVERIFY(now && !seen.contains(now));
            seen.insert(now);
            const QRectF box = now->mapRectToScene(now->boundingRect());
            QVERIFY2(QRectF(0, 0, 1280, 720).contains(box), qPrintable(QDebug::toString(now) + QDebug::toString(box)));
            QTest::keyClick(window_, Qt::Key_Tab);
        } while (window_->activeFocusItem() != first && seen.size() < 200);
        // Strips: name, sound, fader, mute, solo, and 5 device menus. Buses: sound, mute, fader, and 5 device menus. Grid and seven header controls.
        // Apps: playing, saved, search, filter and grouping.
        QCOMPARE(seen.size(), 8 * 5 + 5 + 8 * 3 + 5 + 1 + 7 + 5);
        QVERIFY(seen.contains(item("grid")) && seen.contains(item("power")));
    }

    void keyboardFader() {
        fader(5)->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Down);
        QCOMPARE(value("strip_v1_gain").toDouble(), -1.0);
        QTest::keyClick(window_, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(value("strip_v1_gain").toDouble(), -1.1);
        QTest::keyClick(window_, Qt::Key_PageDown);
        QCOMPARE(value("strip_v1_gain").toDouble(), -7.1);
        QTRY_COMPARE(other_->get("strip.v1.gain").toDouble(), -7.1);
        QTest::keyClick(window_, Qt::Key_Right);
        QCOMPARE(window_->activeFocusItem(), fader(6));
        QTest::keyClick(window_, Qt::Key_End);
        QTRY_COMPARE(other_->get("strip.v2.gain").toDouble(), -60.0);
        QTest::keyClick(window_, Qt::Key_0);
        QTRY_COMPARE(other_->get("strip.v2.gain").toDouble(), 0.0);
        QTest::keyClick(window_, Qt::Key_Tab);  // mute
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_COMPARE(other_->get("strip.v2.mute").toBool(), true);
        QTest::keyClick(window_, Qt::Key_Space);
        QTest::keyClick(window_, Qt::Key_Tab);  // solo
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_COMPARE(other_->get("strip.v2.solo").toBool(), true);
        QVERIFY(desk_.soloActive());
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_VERIFY(!desk_.soloActive());
    }

    void keyboardGrid() {
        auto* grid = item("grid");
        grid->forceActiveFocus();
        QCOMPARE(grid->property("column").toInt(), 5);
        QTest::keyClick(window_, Qt::Key_Down);
        QTest::keyClick(window_, Qt::Key_Right);
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_COMPARE(other_->get("strip.v2.route.A2.on").toBool(), true);
        QTest::keyClick(window_, Qt::Key_Minus);
        QTest::keyClick(window_, Qt::Key_Minus);
        QTRY_COMPARE(other_->get("strip.v2.route.A2.gain").toDouble(), -2.0);
        QTest::keyClick(window_, Qt::Key_0);
        QTRY_COMPARE(other_->get("strip.v2.route.A2.gain").toDouble(), 0.0);
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_COMPARE(other_->get("strip.v2.route.A2.on").toBool(), false);
    }

    void namesAndDevicesByKeyboard() {
        fader(0)->forceActiveFocus();
        for (int i = 0; i < 3; ++i) QTest::keyClick(window_, Qt::Key_Backtab);  // sound, device menu, name
        for (const char c : QByteArray("Guitar")) QTest::keyClick(window_, c);
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_COMPARE(other_->get("strip.in1.label").toString(), QString("Guitar"));
        QCOMPARE(window_->activeFocusItem(), fader(0));

        auto* bus = item("bus0");
        bus->childItems().at(1)->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Space);
        QTest::qWait(300);
        QTest::keyClick(window_, Qt::Key_Down);
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_COMPARE(other_->get("bus.A1.device").toString(), QString("test.output"));
        QTRY_VERIFY(desk_.connected().value("A1").toBool());
    }

    // Opens every page of every kind of sound panel and walks through it with Tab.
    void soundPagesAreReachableByTabAndOnScreen() {
        auto* panel = item("sound");
        const QRectF frame = panel->mapRectToScene(panel->boundingRect());
        const struct { const char* owner; QList<int> stops; } cases[] = {
            // Page keys and Close, then the page's own controls. The first EQ band is a peak, so its gain counts.
            {"strip0", {7 + 2, 7 + 7, 7 + 4, 7 + 9, 7 + 1 + 1 + 6 + 2 + 3, 7 + 3 + 4}},
            {"strip5", {2 + 7 + 4}},
            {"effects", {3 + 3 + 8, 3 + 5 + 8}},
            // Scenes, recorder and player, eight streams, MIDI controls, hotkeys.
            {"extras", {6 + 2, 6 + 8, 6 + 2 + 8 * 6, 6 + 8 * 3 + 8 * 2, 6 + 8 * 10 + 8}},
            {"bus0", {4 + 1 + 9 + 1 + 6 + 2 + 3, 4 + 16, 4 + 6}}};
        for (const auto& c : cases) {
            auto* key = item(c.owner)->property("soundKey").value<QQuickItem*>();
            if (!key) key = item(c.owner);
            key->forceActiveFocus();
            QTest::keyClick(window_, Qt::Key_Space);
            QVERIFY(panel->isVisible() && panel->hasActiveFocus());
            for (int page = 0; page < c.stops.size(); ++page) {
                find(panel, "closeSound")->forceActiveFocus();
                panel->setProperty("page", page);
                QCoreApplication::processEvents();
                QSet<QQuickItem*> seen;
                for (int i = 0; i < 200; ++i) {
                    auto* now = window_->activeFocusItem();
                    if (panel->isAncestorOf(now)) {
                        seen.insert(now);
                        const QRectF box = now->mapRectToScene(now->boundingRect());
                        QVERIFY2(frame.contains(box), qPrintable(QString("%1 page %2 ").arg(c.owner).arg(page) + QDebug::toString(now) + QDebug::toString(box)));
                    }
                    QTest::keyClick(window_, Qt::Key_Tab);
                }
                QCOMPARE(seen.size(), c.stops[page]);
            }
            find(panel, "closeSound")->forceActiveFocus();
            QTest::keyClick(window_, Qt::Key_Escape);
            QVERIFY(!panel->isVisible());
            QCOMPARE(window_->activeFocusItem(), key);
        }
    }

    void soundSettingsByKeyboard() {
        auto* panel = item("sound");
        item("strip0")->property("soundKey").value<QQuickItem*>()->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Return);
        for (int i = 0; i < 7; ++i) QTest::keyClick(window_, Qt::Key_Tab);  // six pages, Close
        QTest::keyClick(window_, Qt::Key_Space);                            // noise switch
        QTRY_COMPARE(other_->get("strip.in1.denoise.on").toBool(), true);
        QTest::keyClick(window_, Qt::Key_Space);
        panel->setProperty("page", 1);
        QCoreApplication::processEvents();
        find(panel, "closeSound")->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Tab);
        QTest::keyClick(window_, Qt::Key_Space);                            // gate switch
        QTRY_COMPARE(other_->get("strip.in1.gate.on").toBool(), true);
        QTest::keyClick(window_, Qt::Key_Tab);
        QTest::keyClick(window_, Qt::Key_Right);
        QTRY_COMPARE(other_->get("strip.in1.gate.threshold").toDouble(), -39.0);
        QTest::keyClick(window_, Qt::Key_0);
        QTRY_COMPARE(other_->get("strip.in1.gate.threshold").toDouble(), -40.0);
        QTest::keyClick(window_, Qt::Key_Tab);
        QTest::keyClick(window_, Qt::Key_Tab);  // attack: finer steps near zero, but never stuck
        for (int i = 0; i < 40; ++i) QTest::keyClick(window_, Qt::Key_Left);
        QTRY_COMPARE(other_->get("strip.in1.gate.attack").toDouble(), 0.0);
        QTest::keyClick(window_, Qt::Key_Right);
        QTRY_COMPARE(other_->get("strip.in1.gate.attack").toDouble(), 1.0);

        panel->setProperty("page", 4);
        QCoreApplication::processEvents();
        find(panel, "eqGraph")->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_4);
        QTest::keyClick(window_, Qt::Key_Up);
        QTest::keyClick(window_, Qt::Key_Up);
        QTest::keyClick(window_, Qt::Key_Right);
        QTRY_COMPARE(other_->get("strip.in1.eq.4.gain").toDouble(), 2.0);
        QTRY_COMPARE(other_->get("strip.in1.eq.4.freq").toDouble(), 2649.0);
        QTest::keyClick(window_, Qt::Key_Escape);
    }

    void effectsByKeyboard() {
        item("effects")->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Return);
        auto* panel = item("sound");
        find(panel, "closeSound")->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Tab);  // length
        QTest::keyClick(window_, Qt::Key_End);
        QTRY_COMPARE(other_->get("reverb.decay").toDouble(), 10.0);
        QTest::keyClick(window_, Qt::Key_0);
        QTRY_COMPARE(other_->get("reverb.decay").toDouble(), 1.8);
        for (int i = 0; i < 3; ++i) QTest::keyClick(window_, Qt::Key_Tab);  // heard on A1
        QTest::keyClick(window_, Qt::Key_Up);
        QTRY_COMPARE(other_->get("bus.A1.return.reverb").toDouble(), 1.0);
        QTest::keyClick(window_, Qt::Key_0);
        QTRY_COMPARE(other_->get("bus.A1.return.reverb").toDouble(), 0.0);
        QTest::keyClick(window_, Qt::Key_Escape);
        QCOMPARE(window_->activeFocusItem(), item("effects"));
    }

    void extrasByKeyboard() {
        auto* panel = item("sound");
        const auto type = [&](const char* text) { for (const char c : QByteArray(text)) QTest::keyClick(window_, c); };
        const auto page = [&](int n) {
            panel->setProperty("page", n);
            QCoreApplication::processEvents();
            find(panel, "closeSound")->forceActiveFocus();
            QTest::keyClick(window_, Qt::Key_Tab);
        };
        const auto scenes = [&] { return desk_.extras()["scenes"].toList(); };
        item("extras")->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Return);

        page(0);
        other_->ask({{"op", "set"}, {"values", QJsonObject{{"strip.v3.gain", -7}}}});
        type("Late night");
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_COMPARE(scenes().size(), 1);
        other_->ask({{"op", "set"}, {"values", QJsonObject{{"strip.v3.gain", 0}}}});
        page(0);
        for (int i = 0; i < 2; ++i) QTest::keyClick(window_, Qt::Key_Tab);  // name, Save, Load
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_COMPARE(value("strip_v3_gain").toDouble(), -7.0);
        QTest::keyClick(window_, Qt::Key_Tab);
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_VERIFY(scenes().value(0).toMap()["hotkey"].toBool());
        page(0);
        for (int i = 0; i < 4; ++i) QTest::keyClick(window_, Qt::Key_Tab);
        QTest::keyClick(window_, Qt::Key_Space);
        QTest::qWait(100);
        QCOMPARE(scenes().size(), 1);  // one press only asks
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_COMPARE(scenes().size(), 0);

        page(1);
        const auto recorder = [&] { return desk_.extras()["recorder"].toMap(); };
        find(panel, "record")->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_VERIFY(recorder()["on"].toBool());
        QTRY_VERIFY(item("recording")->isVisible());
        QTRY_VERIFY(recorder()["seconds"].toDouble() > 0.3);
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_VERIFY(!recorder()["on"].toBool() && !item("recording")->isVisible());
        QCOMPARE(desk_.recordings().size(), 1);
        auto* path = find(find(panel, "playPath"), "input");
        path->forceActiveFocus();
        type("/nowhere.wav");
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_VERIFY(desk_.problem().contains("No such file"));
        path->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_A, Qt::ControlModifier);
        type(desk_.recordings()[0].toMap()["path"].toByteArray().constData());
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_VERIFY(desk_.extras()["player"].toMap()["length"].toDouble() > 0.2);
        QVERIFY(desk_.problem().isEmpty());

        page(2);
        for (int i = 0; i < 5; ++i) QTest::keyClick(window_, Qt::Key_Tab);  // Send, Receive, On, name, bus, address
        type("10.1.2.3:7000");
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_COMPARE(other_->get("net.out.1.to").toString(), QString("10.1.2.3"));
        QCOMPARE(other_->get("net.out.1.port").toInt(), 7000);
        type("nonsense");
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_VERIFY(!desk_.problem().isEmpty());
        QTRY_COMPARE(value("net_out_1_to").toString(), QString("10.1.2.3"));  // back to what the mixer has

        page(3);
        const auto learning = [&] { return desk_.extras()["midi"].toMap()["learning"].toString(); };
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_COMPARE(learning(), QString("strip.in1.gain"));
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_COMPARE(learning(), QString());
        other_->ask({{"op", "set"}, {"values", QJsonObject{{"midi.strip.in1.gain", "cc 1 7"}}}});
        QTRY_COMPARE(value("midi_strip_in1_gain").toString(), QString("cc 1 7"));
        QTest::keyClick(window_, Qt::Key_Delete);
        QTRY_COMPARE(other_->get("midi.strip.in1.gain").toString(), QString());

        page(4);
        QTest::keyClick(window_, Qt::Key_Space);
        QTRY_COMPARE(other_->get("hotkey.strip.in1.mute").toBool(), true);
        QTest::keyClick(window_, Qt::Key_Escape);
        QCOMPARE(window_->activeFocusItem(), item("extras"));
    }

    void busEqChangesAllChannelsTogether() {
        QTest::mouseClick(window_, Qt::LeftButton, {}, centre(item("bus0")->property("soundKey").value<QQuickItem*>()));
        auto* graph = find(item("sound"), "eqGraph");
        QVERIFY(graph);
        // Drag band 3 from its resting place to the upper left.
        const auto at = [&](double freq, double gain) {
            return graph->mapToScene(QPointF(std::log(freq / 20) / std::log(1000.0) * graph->width(), (18 - gain) / 54 * graph->height())).toPoint();
        };
        const QPoint from = at(800, 0), to = at(300, 9);
        QTest::mousePress(window_, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i) QTest::mouseMove(window_, from + (to - from) * i / 10, 5);
        QTest::mouseRelease(window_, Qt::LeftButton, {}, to);
        QTRY_VERIFY(std::abs(other_->get("bus.A1.eq.SR.3.gain").toDouble() - 9) < 0.6);
        QCOMPARE(other_->get("bus.A1.eq.FL.3.gain"), other_->get("bus.A1.eq.SR.3.gain"));
        QVERIFY(std::abs(other_->get("bus.A1.eq.FC.3.freq").toDouble() - 300) < 15);
        QTest::mouseClick(window_, Qt::LeftButton, {}, centre(find(item("sound"), "closeSound")));
        QVERIFY(!item("sound")->isVisible());
    }

    void mouse() {
        auto* f = fader(5);
        const QPoint c = centre(f);
        QTest::mouseDClick(window_, Qt::LeftButton, {}, c);
        QTRY_COMPARE(other_->get("strip.v1.gain").toDouble(), 0.0);
        auto* grid = item("grid");
        const QPoint cell = grid->mapToScene(QPointF((5 + 0.45) * grid->property("columnStep").toDouble(), grid->property("rowHeight").toDouble() / 2)).toPoint();
        QTest::mouseClick(window_, Qt::LeftButton, {}, cell);
        QTRY_COMPARE(other_->get("strip.v1.route.A1.on").toBool(), true);
    }

    void changesAppearWithin100ms() {
        double toOther = 0, toWindow = 0;
        QElapsedTimer clock;
        auto* f = fader(7);
        f->forceActiveFocus();
        QTest::qWait(100);
        other_->clear();
        for (int i = 0; i < 50; ++i) {
            clock.start();
            QTest::keyClick(window_, Qt::Key_Down, Qt::ShiftModifier);
            QCOMPARE(other_->next()["event"].toString(), QString("changed"));
            toOther = std::max(toOther, clock.nsecsElapsed() / 1e6);
        }
        for (int i = 1; i <= 50; ++i) {
            clock.start();
            other_->write({{"op", "set"}, {"values", QJsonObject{{"strip.v3.gain", -i}}}});
            while (f->property("value").toDouble() != -i && clock.elapsed() < 1000) QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 5);
            toWindow = std::max(toWindow, clock.nsecsElapsed() / 1e6);
        }
        // The real command line tool, including the time it takes to start.
        clock.start();
        QProcess::startDetached(QCoreApplication::applicationDirPath() + "/eightbusctl", {"set", "strip.v3.gain", "-55"});
        while (f->property("value").toDouble() != -55 && clock.elapsed() < 2000) QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 5);
        qInfo("slowest: window to others %.1f ms, others to window %.1f ms, eightbusctl from launch to window %.1f ms", toOther, toWindow, clock.nsecsElapsed() / 1e6);
        QVERIFY(toOther < 100 && toWindow < 100);
        QCOMPARE(f->property("value").toDouble(), -55.0);
    }

    void draggingIsNotPulledBack() {
        auto* f = fader(6);
        QVERIFY(QMetaObject::invokeMethod(f, "change", Q_ARG(QVariant, 0)));
        QTest::qWait(50);
        QPoint p = f->mapToScene(QPointF(f->width() / 2, 0)).toPoint() + QPoint(0, 5 + int((1 - std::pow(60.0 / 72, 1.6)) * (f->height() - 14)));
        QTest::mousePress(window_, Qt::LeftButton, {}, p);
        double last = 0;
        for (int i = 0; i < 60; ++i) {
            QTest::mouseMove(window_, p += QPoint(0, 1));
            QTest::qWait(4);
            const double now = f->property("value").toDouble();
            QVERIFY2(now <= last, qPrintable(QString("%1 after %2").arg(now).arg(last)));
            last = now;
        }
        QTest::mouseRelease(window_, Qt::LeftButton, {}, p);
        QVERIFY(last < -8);
        QTRY_COMPARE(other_->get("strip.v2.gain").toDouble(), last);
    }

    void survivesAMixerRestart() {
        QTest::mouseClick(window_, Qt::LeftButton, {}, centre(item("power")));
        if (desk_.preferences().value("confirmStop").toBool()) {
            QTRY_VERIFY(item("confirmStop") && item("confirmStop")->isVisible());
            QTest::mouseClick(window_, Qt::LeftButton, {}, centre(item("confirmStop")));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!desk_.running(), 5000);
        QTRY_VERIFY(item("status")->property("text").toString().contains("stopped"));
        QTest::qWait(1000);
        QTest::mouseClick(window_, Qt::LeftButton, {}, centre(item("power")));
        QTRY_VERIFY_WITH_TIMEOUT(desk_.running() && desk_.audio(), 8000);
        QTRY_COMPARE(value("strip_in1_label").toString(), QString("Guitar"));
        QTRY_COMPARE(value("strip_v3_gain").toDouble(), -55.0);
    }

    void restartsFromTrayCommand() {
        QVERIFY(QMetaObject::invokeMethod(window_, "requestPower", Q_ARG(QVariant, QVariant(true))));
        QTRY_VERIFY(item("confirmStop") && item("confirmStop")->isVisible());
        QCOMPARE(item("confirmStop")->property("text").toString(), QString("Restart mixer"));
        QSignalSpy changes(&desk_, &eightbus::Desk::runningChanged);
        QTest::mouseClick(window_, Qt::LeftButton, {}, centre(item("confirmStop")));
        QTRY_VERIFY_WITH_TIMEOUT(changes.count() >= 2 && !desk_.restarting() &&
                                 desk_.running() && desk_.audio(), 15000);
        QTRY_COMPARE(value("strip_in1_label").toString(), QString("Guitar"));
    }
};

QTEST_MAIN(WindowTest)
#include "window_test.moc"
