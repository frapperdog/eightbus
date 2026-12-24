import QtQuick
import "."

Item {
    id: root
    readonly property var recorder: desk.extras.recorder || ({})
    readonly property var player: desk.extras.player || ({})
    property var files: []
    function refresh() { files = desk.recordings() }
    function fileName(path) { return path ? path.slice(path.lastIndexOf("/") + 1) : "" }
    readonly property bool recording: recorder.on === true
    onRecordingChanged: refresh()
    Component.onCompleted: refresh()

    Text { text: qsTr("Record"); y: 5; color: Theme.ink; font.pixelSize: Theme.body; font.weight: Font.DemiBold }
    Row {
        x: 66
        spacing: 6
        enabled: !root.recording
        opacity: enabled ? 1 : 0.5
        DevicePicker { width: 74; plain: true; name: qsTr("Bus to record"); choices: Theme.buses.map(b => ({ name: b, description: qsTr("Bus %1").arg(b) })); device: desk.values.recorder_bus; onChosen: (v) => desk.set("recorder.bus", v) }
        DevicePicker { width: 88; plain: true; name: qsTr("Channels to record"); choices: Theme.channelCounts; device: String(desk.values.recorder_channels); onChosen: (v) => desk.set("recorder.channels", Number(v)) }
        DevicePicker { width: 88; plain: true; name: qsTr("File quality"); choices: [{ name: "16-bit", description: qsTr("16-bit") }, { name: "24-bit", description: qsTr("24-bit") }, { name: "float", description: qsTr("32-bit float") }]
            device: desk.values.recorder_format; onChosen: (v) => desk.set("recorder.format", v) }
    }
    Key {
        objectName: "record"
        anchors.right: parent.right
        width: 104; height: 26
        accent: true
        on: root.recording
        text: on ? qsTr("Stop %1").arg(Theme.clock(root.recorder.seconds)) : qsTr("Record")
        name: on ? qsTr("Stop recording") : qsTr("Start recording")
        onToggled: desk.run(on ? "record.stop" : "record.start", {})
    }
    Text {
        y: 34
        width: parent.width
        readonly property bool bad: !!root.recorder.problem || root.recorder.lost > 0
        text: root.recorder.problem ? qsTr("Recording stopped: %1. What was recorded is kept.").arg(root.recorder.problem)
            : root.recorder.lost > 0 ? qsTr("The disk was too slow. %1 s are missing.").arg(root.recorder.lost)
            : root.recording ? qsTr("Recording to %1").arg(root.fileName(root.recorder.file))
            : root.recorder.file ? qsTr("Saved as %1").arg(root.fileName(root.recorder.file)) : qsTr("Recordings go to \u201cEightbus\u201d in your music folder.")
        color: bad ? Theme.alarm : Theme.quiet
        font.pixelSize: Theme.small
        elide: Text.ElideMiddle
    }

    Rectangle { y: 58; width: parent.width; height: 1; color: Theme.line }
    Text { text: qsTr("Play"); y: 73; color: Theme.ink; font.pixelSize: Theme.body; font.weight: Font.DemiBold }
    Row {
        x: 66; y: 68
        spacing: 6
        DevicePicker { width: 104; plain: true; name: qsTr("Strip to play into"); choices: ["v1", "v2", "v3"].map((v, i) => ({ name: v, description: Theme.stripTitles[5 + i] })); device: desk.values.player_strip; onChosen: (v) => desk.set("player.strip", v) }
        Key { width: 58; height: 26; text: qsTr("Repeat"); tint: Theme.busInk; on: desk.values.player_loop; onToggled: desk.set("player.loop", !on) }
        Key { width: 88; height: 26; text: qsTr("Open folder"); name: qsTr("Open the recordings folder"); accent: true; Accessible.role: Accessible.Button; onToggled: desk.openRecordings() }
    }
    Key {
        objectName: "stopPlaying"
        visible: root.player.on === true
        anchors.right: parent.right
        y: 68; width: 104; height: 26
        on: true
        tint: Theme.solo
        text: qsTr("Stop %1").arg(Theme.clock(root.player.seconds))
        name: qsTr("Stop playing")
        onToggled: desk.run("play.stop", {})
    }
    Entry {
        objectName: "playPath"
        y: 102
        width: parent.width
        maximum: 4096
        placeholder: qsTr("Drop a WAV file here, or type where it is")
        value: root.player.on ? root.player.file : ""
        onEntered: (text) => { if (text !== "") desk.play(text) }
        DropArea { anchors.fill: parent; onDropped: (drop) => { if (drop.hasUrls) desk.play(String(drop.urls[0])) } }
    }
    Text { visible: root.files.length === 0; y: 142; text: qsTr("Your recordings will be listed here."); color: Theme.quiet; font.pixelSize: Theme.body }
    ScrollList {
        y: 134
        width: parent.width
        height: parent.height - y
        Repeater {
            model: root.files
            Item {
                id: row
                required property var modelData
                readonly property bool playing: root.player.on === true && root.player.file === modelData.path
                width: parent.width
                height: 30
                Text { width: parent.width - 80; anchors.verticalCenter: parent.verticalCenter; text: row.modelData.name; color: Theme.ink; font.pixelSize: Theme.body; elide: Text.ElideMiddle }
                Key { anchors { right: parent.right; verticalCenter: parent.verticalCenter } width: 64; tint: Theme.solo; accent: true; on: row.playing; text: on ? qsTr("Playing") : qsTr("Play"); name: qsTr("Play %1").arg(row.modelData.name)
                    onToggled: on ? desk.run("play.stop", {}) : desk.play(row.modelData.path) }
            }
        }
    }
}
