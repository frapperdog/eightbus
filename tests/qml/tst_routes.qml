import QtQuick
import QtTest
import "../../src/ui/qml"

Item {
    width: 540; height: 400
    QtObject {
        id: desk
        property var apps: []
        property var savedApps: []
        property var values: ({})
        property bool running: true
        property int count: 0
        signal appReply(int id, string error, int skipped, int total)
        function run(op, args) { return ++count }
    }
    AppPanel {
        id: panel
        anchors.fill: parent
        stripColours: Theme.cables
    }
    TestCase {
        name: "AppRouting"
        when: windowShown
        function stream(serial, route, movable = true) {
            return { id: 7, serial, app: "chat", name: "Chat", media: "Call", image: "",
                strip: "v3", target: "v3", route, movable, mute: false, volume: 50, playing: true }
        }
        function init() {
            panel.undo = null
            panel.notice = ""
            desk.count = 0
            desk.apps = [stream("81", "moving")]
        }
        function test_onlyConfirmedLinksShowSuccess() {
            panel.send(panel.apps[0], "v3")
            const hint = findChild(panel, "appsHint")
            verify(hint.text.includes("Moving"))
            desk.apps = [stream("81", "unconfirmed")]
            verify(hint.text.includes("0 of 1"))
            desk.apps = [stream("81", "connected")]
            verify(hint.text.includes("connected to V3"))
        }
        function test_partialAndRejectedMoves() {
            const other = stream("82", "", false)
            other.id = 8
            desk.apps = [desk.apps[0], other]
            panel.send(panel.apps[0], "v3")
            desk.appReply(1, "", 1, 2)
            verify(panel.notice.includes("1 of 2"))
            panel.send(panel.apps[0], "v2")
            desk.appReply(2, "cannot move", 0, 0)
            verify(panel.notice.includes("cannot move"))
            compare(panel.undo, null)
        }
        function test_undoSkipsReusedIds() {
            panel.send(panel.describeStream(panel.apps[0], desk.apps[0], 1), "v1")
            desk.apps = [stream("92", "connected")]
            panel.undo.run()
            compare(desk.count, 1)
        }
    }
}
