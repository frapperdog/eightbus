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
        property bool profilesAvailable: true
        property var preferences: ({appPeaks: 0})
        property var last: ({})
        function themeIcon(name) { return "" }
        signal appReply(int id, string error, int skipped, int total)
        function run(op, args) { last = { op, args }; return ++count }
        function set(key, value) {}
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
        function test_profileSaveAndReset() {
            panel.editProfile(panel.apps[0])
            const editor = findChild(panel, "appProfile")
            verify(editor.visible)
            editor.saveVolume = true
            editor.saveMute = true
            editor.save()
            compare(desk.last.op, "app.profile")
            compare(desk.last.args.app, "chat")
            compare(desk.last.args.profile.volume, 50)
            compare(desk.last.args.profile.mute, false)
            desk.appReply(desk.count, "", 0, 0)
            tryCompare(editor, "visible", false)
            panel.editProfile(panel.apps[0])
            editor.save()
            compare(Object.keys(desk.last.args.profile).length, 0)
            desk.appReply(desk.count, "", 0, 0)
        }
        function test_onlyRememberAppWideControls() {
            const s = stream("81", "connected")
            s.profile = {volume: 50, mute: false}
            desk.apps = [s]
            panel.mute(panel.apps[0], true)
            compare(desk.last.op, "app.level")
            compare(desk.last.args.field, "mute")
            compare(desk.last.args.value, true)
            panel.setVolume(panel.volumesOf(panel.apps[0]), 60, panel.apps[0])
            compare(desk.last.args.value, 60)
            panel.mute(panel.describeStream(panel.apps[0], s, 1), false)
            compare(desk.count, 2)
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
