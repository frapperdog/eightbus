import QtQuick
import QtQuick.Controls.Basic
import "."

Rectangle {
    id: root
    required property var stripColours
    color: Theme.panel
    radius: 6

    Text { id: heading; x: 14; y: 12; text: qsTr("Apps playing sound"); color: Theme.ink; font.pixelSize: Theme.body; font.weight: Font.DemiBold }
    Text {
        id: hint
        x: 14
        width: parent.width - 28
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 12
        wrapMode: Text.WordWrap
        text: qsTr("To bring an app into the mixer, choose Eightbus V1, V2 or V3 as its output in your desktop\u2019s sound settings.")
        color: Theme.quiet
        font.pixelSize: Theme.small
    }
    Text {
        visible: list.count === 0
        x: 14; y: 44
        text: desk.running ? qsTr("Nothing is playing right now.") : qsTr("Start the mixer to see apps here.")
        color: Theme.quiet
        font.pixelSize: Theme.body
    }
    ListView {
        id: list
        objectName: "appList"
        anchors { left: parent.left; right: parent.right; top: heading.bottom; bottom: hint.top; margins: 8 }
        clip: true
        // A count keeps the rows alive while values change, so a slider can be dragged.
        model: desk.apps.length
        ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
        delegate: Item {
            id: row
            required property int index
            readonly property var app: desk.apps[index] || ({ id: 0, name: "", media: "", volume: 0, mute: false, strip: "" })
            readonly property int strip: Theme.strips.indexOf(app.strip)
            width: ListView.view.width - 10
            height: 44
            Rectangle { x: 4; y: 8; width: 4; height: 28; radius: 2; color: row.strip < 0 ? Theme.line : root.stripColours[row.strip] }
            Column {
                x: 16
                width: 130
                anchors.verticalCenter: parent.verticalCenter
                Text { width: parent.width; text: row.app.name; color: Theme.ink; font.pixelSize: Theme.body; elide: Text.ElideRight }
                Text { width: parent.width; text: row.strip < 0 ? qsTr("Not in the mixer") : row.app.strip.toUpperCase() + (row.app.media ? "  " + row.app.media : ""); color: Theme.quiet; font.pixelSize: Theme.small; elide: Text.ElideRight }
            }
            Key {
                x: 154
                width: 44
                anchors.verticalCenter: parent.verticalCenter
                lightBar: true
                text: qsTr("Mute"); name: qsTr("Mute %1").arg(row.app.name)
                on: row.app.mute
                onToggled: desk.set("app." + row.app.id + ".mute", !row.app.mute)
            }
            Slider {
                id: volume
                objectName: "appVolume"
                x: 204
                width: parent.width - x - 44
                anchors.verticalCenter: parent.verticalCenter
                from: 0; to: 100; stepSize: 1
                Accessible.name: qsTr("%1 volume").arg(row.app.name)
                // The app under the pointer when the drag began, in case the list changes meanwhile.
                property int held: 0
                onPressedChanged: if (pressed) held = row.app.id
                onMoved: desk.set("app." + (pressed ? held : row.app.id) + ".volume", value)
                // Follow the app, except while it is being dragged.
                Binding { target: volume; property: "value"; value: Math.min(100, row.app.volume); when: !volume.pressed; restoreMode: Binding.RestoreNone }
                background: Rectangle { x: 7; y: volume.height / 2 - 2; width: volume.width - 14; height: 4; radius: 2; color: Theme.well }
                handle: Rectangle {
                    x: volume.visualPosition * (volume.width - width)
                    y: (volume.height - height) / 2
                    width: 14; height: 20; radius: 3
                    color: Theme.busInk
                    border.width: volume.activeFocus ? 2 : 0
                    border.color: Theme.solo
                }
            }
            Text {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: Math.round(row.app.volume) + "%"
                font.family: Theme.mono
                color: Theme.ink
                font.pixelSize: Theme.small
            }
        }
    }
}
