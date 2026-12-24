import QtQuick
import "."

Item {
    id: root
    required property int bus
    property bool compact: false
    property string nickname: ""
    readonly property string key: Theme.buses[bus]
    readonly property bool hardware: bus < 5
    property bool selected: false
    property alias soundKey: soundKey
    signal soundRequested()
    readonly property bool processed: {
        const v = (name) => desk.values["bus_" + key + "_" + name]
        if (v("eq_on") || v("mono") || v("mode") !== "direct" || v("limiter_ceiling") < 0 || v("return_reverb") || v("return_delay")) return true
        return Theme.channels.some(c => v("trim_" + c) !== 0 || v("delay_" + c) !== 0)
    }
    readonly property bool muted: desk.values["bus_" + key + "_mute"]

    Key {
        id: soundKey
        width: !root.compact && root.nickname ? 104 : 28
        height: 26
        anchors.verticalCenter: parent.verticalCenter
        text: root.compact || !root.nickname ? root.key : root.key + "  " + root.nickname

        textSize: Theme.body
        name: qsTr("Sound settings for bus %1").arg(root.key) + (root.processed ? qsTr(", in use") : "")
        accent: true
        tint: Theme.busInk
        on: root.selected
        onToggled: root.soundRequested()
        // A bar under the name says that this bus changes the sound.
        Rectangle { visible: root.processed; x: 6; y: parent.height - 5; width: parent.width - 12; height: 2; color: root.selected ? Theme.well : Theme.ink }
    }
    DevicePicker {
        id: picker
        visible: root.hardware && !root.compact
        x: soundKey.width + 4
        width: 174 - x
        anchors.verticalCenter: parent.verticalCenter
        name: qsTr("Device for bus %1").arg(root.key)
        choices: desk.outputs
        device: root.hardware ? desk.values["bus_" + root.key + "_device"] : ""
        onChosen: (node) => desk.set("bus." + root.key + ".device", node)
    }
    Text {
        visible: !root.hardware && !root.compact
        x: soundKey.width + 4
        width: 174 - x
        anchors.verticalCenter: parent.verticalCenter
        text: qsTr("Mic \u201cEightbus %1\u201d").arg(root.key)
        elide: Text.ElideRight
        color: Theme.quiet
        font.pixelSize: Theme.small
    }
    Key {
        id: mute
        x: root.compact ? 34 : 180
        width: 44
        anchors.verticalCenter: parent.verticalCenter
        lightBar: true
        text: qsTr("Mute"); name: qsTr("Mute bus %1").arg(root.key)
        on: root.muted
        onToggled: desk.set("bus." + root.key + ".mute", !root.muted)
    }
    Item {
        x: root.compact ? 86 : 232
        width: parent.width - x - 50
        height: parent.height
        Meter {
            id: meter
            frame: desk.meterTick
            online: desk.running && desk.audio
            x: 7; y: 3
            width: parent.width - 14
            height: 9
            channels: 2
            horizontal: true
            // Left and right, each showing the loudest channel on its side.
            level: (c) => {
                const t = desk.meterTick, b = root.bus
                const side = c === 0 ? [0, 2, 3, 4, 6] : [1, 2, 3, 5, 7]
                return Math.max(...side.map(i => desk.bus(b, i, t)))
            }
        }
        Fader {
            id: busFader
            y: 13
            width: parent.width
            height: parent.height - 14
            horizontal: true
            name: qsTr("Bus %1 level").arg(root.key)
            value: desk.values["bus_" + root.key + "_gain"]
            onMoved: (db) => desk.set("bus." + root.key + ".gain", db)
        }
    }
    Rectangle {
        anchors.right: parent.right
        width: 42; height: 14; radius: 3
        color: meter.clipped ? meter.red : Theme.well
        Text {
            anchors.centerIn: parent
            text: meter.clipped ? qsTr("CLIP") : meter.peak <= -100 ? "—" : meter.peak.toFixed(1)
            color: meter.clipped ? Theme.well : meter.peak >= -6 ? meter.amber : Theme.quiet
            font.family: Theme.mono; font.pixelSize: 10; font.bold: true
        }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Reset %1 peak").arg(root.key)
        Accessible.onPressAction: meter.reset()
        MouseArea { anchors.fill: parent; onClicked: meter.reset() }
    }
    GainReadout {
        anchors.right: parent.right
        y: 13 + (parent.height - 14 - height) / 2
        fader: busFader
    }
}
