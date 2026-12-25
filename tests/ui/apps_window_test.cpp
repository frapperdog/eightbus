// Drives the Apps panel with a keyboard and mouse. Started by tests/integration/apps_window.py, which plays
// Music, Browser with two tabs, and Zither, and has the mixer remember Chat, which does not run.
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest>

#include "ui/desk.hpp"
#include "ui/icons.hpp"

class AppsWindowTest : public QObject {
    Q_OBJECT
    eightbus::Desk desk_;
    QQmlApplicationEngine engine_;
    QQuickWindow* window_ = nullptr;
    QQuickItem* panel_ = nullptr;

    static QQuickItem* find(QQuickItem* root, const QString& name) {
        if (!root) return nullptr;
        if (root->objectName() == name) return root;
        for (auto* child : root->childItems())
            if (auto* hit = find(child, name)) return hit;
        return nullptr;
    }
    QQuickItem* item(const QString& name) { return find(window_->contentItem(), name); }
    static QPoint centre(QQuickItem* i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); }
    void click(QQuickItem* i, Qt::MouseButton button = Qt::LeftButton) { QTest::mouseClick(window_, button, {}, centre(i)); }

    static QQuickItem* rowIn(QQuickItem* i, const QString& name) {
        if (i->isVisible() && i->property("row").isValid() && i->property("panel").isValid()) {
            const auto row = i->property("row").value<QVariantMap>();
            if (row["name"] == name && row["kind"] != "head") return i;
        }
        for (auto* child : i->childItems())
            if (auto* hit = rowIn(child, name)) return hit;
        return nullptr;
    }
    QQuickItem* row(const QString& name) { return rowIn(item(panel_->property("showSaved").toBool() ? "savedList" : "appList"), name); }
    QStringList names() {
        QStringList list;
        for (const QVariant& r : panel_->property("rows").toList()) list << r.toMap()["name"].toString();
        return list;
    }
    // Where the mixer says a stream plays.
    QString place(const QString& title) {
        for (const QVariant& a : desk_.apps())
            if (a.toMap()["media"] == title) return a.toMap()["strip"].toString();
        return "gone";
    }
    QVariantMap stream(const QString& title) {
        for (const QVariant& a : desk_.apps())
            if (a.toMap()["media"] == title) return a.toMap();
        return {};
    }
    QString savedPlace(const QString& app) {
        for (const QVariant& a : desk_.savedApps())
            if (a.toMap()["app"] == app) return a.toMap()["strip"].toString();
        return {};
    }
    // Opens the list with the mouse and picks a line of it.
    void choose(QQuickItem* picker, int line) {
        click(picker);
        auto* popup = picker->property("popup").value<QObject*>();
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::qWait(60);  // its lines need a moment to appear
        auto* content = popup->property("contentItem").value<QQuickItem*>();
        QTest::mouseClick(window_, Qt::LeftButton, {}, content->mapToScene(QPointF(30, 28 * line + 14)).toPoint());
        QTRY_VERIFY(!popup->property("visible").toBool());
    }
    void dragOnto(QQuickItem* from, QPoint to, bool letGo = true) {
        const QPoint start = centre(find(from, "grip"));
        QTest::mousePress(window_, Qt::LeftButton, {}, start);
        for (int i = 1; i <= 8; ++i) QTest::mouseMove(window_, start + (to - start) * i / 8, 5);
        if (letGo) QTest::mouseRelease(window_, Qt::LeftButton, {}, to);
    }

private slots:
    void initTestCase() {
        engine_.addImageProvider("appicon", new eightbus::AppIcons);
        engine_.rootContext()->setContextProperty("desk", &desk_);
        engine_.load(QUrl("qrc:/eightbus/Main.qml"));
        QVERIFY(!engine_.rootObjects().isEmpty());
        window_ = qobject_cast<QQuickWindow*>(engine_.rootObjects().first());
        window_->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window_));
        panel_ = item("appPanel");
        QTRY_COMPARE_WITH_TIMEOUT(desk_.apps().size(), 4, 5000);
        QTRY_COMPARE(names(), (QStringList{"Browser", "Music", "Zither"}));
    }

    void showsTheAppsOwnIcon() {
        QTRY_VERIFY(row("Music"));
        QTest::qWait(100);
        const QPoint at = row("Music")->mapToScene(QPointF(28 + 14, 22)).toPoint();
        QCOMPARE(window_->grabWindow().pixelColor(at), QColor("#ff00ff"));
        QVERIFY(row("Zither")->property("row").toMap()["image"].toString().isEmpty());
    }

    void movesAnAppFromItsList() {
        choose(find(row("Music"), "place"), 1);
        QTRY_COMPARE(place("Song"), QString("v2"));
        QTRY_COMPARE(find(row("Music"), "place")->property("place").toString(), QString("v2"));
        choose(find(row("Music"), "place"), 3);
        QTRY_COMPARE(place("Song"), QString());
    }

    void undoesAMove() {
        choose(find(row("Music"), "place"), 0);
        QTRY_COMPARE(place("Song"), QString("v1"));
        click(item("appUndo"));
        QTRY_COMPARE(place("Song"), QString());
        QVERIFY(!item("appUndo")->isVisible());
    }

    void movesByKeyboard() {
        auto* picker = find(row("Music"), "place");
        picker->forceActiveFocus();
        QTest::keyClick(window_, Qt::Key_Space);
        QTest::qWait(250);
        QTest::keyClick(window_, Qt::Key_Up);
        QTest::keyClick(window_, Qt::Key_Return);
        QTRY_COMPARE(place("Song"), QString("v3"));
        QCOMPARE(window_->activeFocusItem(), picker);  // the row is still the same one
    }

    void remembersAndForgets() {
        click(find(row("Music"), "remember"));
        QTRY_COMPARE(savedPlace("music"), QString("v3"));
        QTRY_VERIFY(find(row("Music"), "remember")->property("on").toBool());
        choose(find(row("Music"), "place"), 1);  // a remembered app stays remembered where it goes
        QTRY_COMPARE(savedPlace("music"), QString("v2"));
        QTRY_COMPARE(place("Song"), QString("v2"));
        click(item("appUndo"));
        QTRY_COMPARE(savedPlace("music"), QString("v3"));
        QTRY_COMPARE(place("Song"), QString("v3"));
        click(find(row("Music"), "remember"));
        QTRY_COMPARE(savedPlace("music"), QString());
        QCOMPARE(place("Song"), QString("v3"));
    }

    void streamsMoveAloneOrTogether() {
        QVERIFY(!row("Tab one"));
        QVERIFY(QMetaObject::invokeMethod(panel_, "toggleOpen", Q_ARG(QVariant, "browser")));
        QTRY_VERIFY(row("Tab one") && row("Tab two"));
        choose(find(row("Tab two"), "place"), 0);
        QTRY_COMPARE(place("Tab two"), QString("v1"));
        QCOMPARE(place("Tab one"), QString());
        QTRY_COMPARE(find(row("Browser"), "place")->property("place").toString(), QString("mixed"));
        QVERIFY(!find(row("Browser"), "remember")->isEnabled());
        choose(find(row("Browser"), "place"), 1);
        QTRY_VERIFY(place("Tab one") == "v2" && place("Tab two") == "v2");
        click(item("appUndo"));
        QTRY_VERIFY(place("Tab one") == "" && place("Tab two") == "v1");
        choose(find(row("Browser"), "place"), 3);
        QTRY_COMPARE(place("Tab two"), QString());
        QVERIFY(QMetaObject::invokeMethod(panel_, "toggleOpen", Q_ARG(QVariant, "browser")));
        QTRY_VERIFY(!row("Tab one"));
    }

    void volumeAndMuteReachAllStreams() {
        auto* slider = find(row("Browser"), "appVolume");
        slider->forceActiveFocus();
        for (int i = 0; i < 20; ++i) QTest::keyClick(window_, Qt::Key_Left);
        QTRY_COMPARE(qRound(stream("Tab one")["volume"].toDouble()), 80);
        QTRY_COMPARE(qRound(stream("Tab two")["volume"].toDouble()), 80);
        desk_.set(QString("app.%1.volume").arg(stream("Tab two")["id"].toInt()), 40);
        QTRY_COMPARE(qRound(stream("Tab two")["volume"].toDouble()), 40);
        // Dragging keeps the proportion between the streams.
        const QPointF knob(slider->width() * 0.8, slider->height() / 2);
        QPoint p = slider->mapToScene(knob).toPoint();
        QTest::mousePress(window_, Qt::LeftButton, {}, p);
        for (int i = 0; i < 25; ++i) QTest::mouseMove(window_, p -= QPoint(1, 0), 8);
        QTest::mouseRelease(window_, Qt::LeftButton, {}, p);
        QTRY_VERIFY(stream("Tab one")["volume"].toDouble() < 70);
        QTest::qWait(150);
        QVERIFY(std::abs(stream("Tab one")["volume"].toDouble() / stream("Tab two")["volume"].toDouble() - 2) < 0.1);
        click(find(row("Browser"), "mute"));
        QTRY_VERIFY(stream("Tab one")["mute"].toBool() && stream("Tab two")["mute"].toBool());
        click(find(row("Browser"), "mute"));
        QTRY_VERIFY(!stream("Tab one")["mute"].toBool() && !stream("Tab two")["mute"].toBool());
    }

    void searchFilterAndGroups() {
        auto* input = find(item("appSearch"), "input");
        input->forceActiveFocus();
        for (const char c : QByteArray("zit")) QTest::keyClick(window_, c);
        QCOMPARE(names(), QStringList{"Zither"});
        QTest::keyClick(window_, Qt::Key_Escape);
        QCOMPARE(names().size(), 3);
        input->forceActiveFocus();
        for (const char c : QByteArray("tab two")) QTest::keyClick(window_, c);  // finds the stream and shows it
        QStringList found = names();
        found.sort();
        QCOMPARE(found, (QStringList{"Browser", "Tab one", "Tab two"}));
        QTest::keyClick(window_, Qt::Key_Escape);
        click(item("appFilter"));
        QCOMPARE(names(), QStringList{"Music"});
        click(item("appFilter"));
        QCOMPARE(names(), (QStringList{"Browser", "Zither"}));
        click(item("appFilter"));
        click(item("appGroup"));
        QCOMPARE(names(), (QStringList{"V3", "Music", "Default", "Browser", "Zither"}));
        click(item("appGroup"));
        QCOMPARE(names().size(), 3);
    }

    void rightClickMenu() {
        QTest::qWait(60);  // the rows that the last test filtered need a moment to be replaced
        click(find(row("Zither"), "grip"), Qt::RightButton);
        auto* menu = panel_->findChild<QObject*>("appMenu");
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(menu->property("row").toMap()["name"].toString(), QString("Zither"));
        QTest::qWait(60);  // its lines get their places when the next picture is drawn
        auto* content = menu->property("contentItem").value<QQuickItem*>();
        QTest::mouseClick(window_, Qt::LeftButton, {}, content->mapToScene(QPointF(40, 15)).toPoint());
        QTRY_COMPARE(place("Concert"), QString("v1"));
        QTRY_VERIFY(!menu->property("visible").toBool());
    }

    void savedPageEditsAppsThatDoNotRun() {
        click(item("showSaved"));
        QTRY_VERIFY(row("chat"));
        QVERIFY(!row("chat")->property("row").toMap()["running"].toBool());
        choose(find(row("chat"), "savedPlace"), 0);
        QTRY_COMPARE(savedPlace("chat"), QString("v1"));
        QTRY_VERIFY(row("chat"));
        click(find(row("chat"), "forget"));
        QTRY_COMPARE(savedPlace("chat"), QString());
        QTRY_VERIFY(item("appsEmpty")->isVisible());
        click(item("appUndo"));
        QTRY_COMPARE(savedPlace("chat"), QString("v1"));
        click(item("showPlaying"));
        QTRY_VERIFY(row("Music"));
    }

    void dragsOntoAStrip() {
        auto* layer = item("dropLayer");
        QVERIFY(!layer->isVisible());
        dragOnto(row("Zither"), centre(item("strip6")), false);
        QVERIFY(layer->isVisible());
        QCOMPARE(layer->property("over").toInt(), 6);
        QTest::mouseRelease(window_, Qt::LeftButton, {}, centre(item("strip6")));
        QVERIFY(!layer->isVisible());
        QTRY_COMPARE(place("Concert"), QString("v2"));
    }

    void droppingElsewhereChangesNothing() {
        dragOnto(row("Zither"), centre(item("strip1")));   // a microphone strip
        dragOnto(row("Zither"), centre(item("grid")));
        dragOnto(row("Zither"), centre(item("appSearch")));
        dragOnto(row("Zither"), centre(item("strip5")), false);
        QTest::keyClick(window_, Qt::Key_Escape);
        QVERIFY(!item("dropLayer")->isVisible());
        QTest::mouseMove(window_, centre(item("strip7")));  // still held down
        QVERIFY(!item("dropLayer")->isVisible());
        QTest::mouseRelease(window_, Qt::LeftButton, {}, centre(item("strip7")));
        QTest::qWait(400);
        QCOMPARE(place("Concert"), QString("v2"));
    }

    void everythingIsReachableByTab() {
        QVERIFY(QMetaObject::invokeMethod(panel_, "toggleOpen", Q_ARG(QVariant, "browser")));
        QTRY_VERIFY(row("Tab two"));
        const QRectF frame = panel_->mapRectToScene(panel_->boundingRect());
        item("showPlaying")->forceActiveFocus();
        QSet<QQuickItem*> seen;
        while (panel_->isAncestorOf(window_->activeFocusItem()) && seen.size() < 100) {
            auto* now = window_->activeFocusItem();
            seen.insert(now);
            QTRY_VERIFY2(frame.contains(now->mapRectToScene(now->boundingRect())), qPrintable(QDebug::toString(now)));
            QTest::keyClick(window_, Qt::Key_Tab);
        }
        // Five at the top. An app: place, remember, mute, volume. A stream: no remember. Browser also has its arrow. Undo may be there.
        const int expected = 5 + 3 * 4 + 1 + 2 * 3 + (item("appUndo")->isVisible() ? 1 : 0);
        QCOMPARE(seen.size(), expected);
        QVERIFY(QMetaObject::invokeMethod(panel_, "toggleOpen", Q_ARG(QVariant, "browser")));
    }
};

QTEST_MAIN(AppsWindowTest)
#include "apps_window_test.moc"
