import QtQuick
import QtQuick.Controls.Basic as Controls
import "."

Rectangle {
    id: root
    required property int strip
    readonly property string key: Theme.strips[strip]
    readonly property bool physical: strip < 5
    required property color tint
    readonly property string label: desk.values["strip_" + key + "_label"] || Theme.stripTitles[strip]
    readonly property bool muted: desk.values["strip_" + key + "_mute"]
    readonly property bool soloed: desk.values["strip_" + key + "_solo"]
    property alias fader: fader
    property alias soundKey: soundKey
    property bool selected: false
    property bool canHide: true
    signal hideRequested()
    signal sideways(int step)
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (point) => context.popup(point.position.x, point.position.y)
    }
    Controls.Menu {
        id: context
        objectName: "stripMenu" + root.strip
        width: 214; padding: 5
        margins: 8
        background: Rectangle { radius: 6; color: Theme.panel; border.color: Theme.line }
        component ActionItem: Controls.MenuItem {
            id: action
            height: 30
            contentItem: Text {
                text: action.text; textFormat: Text.PlainText
                font.pixelSize: Theme.body; verticalAlignment: Text.AlignVCenter
                color: action.enabled ? Theme.ink : Theme.quiet
                opacity: action.enabled ? 1 : 0.6
            }
            background: Rectangle { color: action.highlighted ? Theme.line : "transparent"; radius: 3 }
        }
        ActionItem { text:qsTr("Copy processing"); onTriggered:desk.copyProcessing(root.strip) }
        ActionItem {
            text:qsTr("Paste processing")
            enabled:desk.copiedStrip >= 0 && (desk.copiedStrip < 5) === root.physical
            onTriggered:desk.applyProcessing(root.strip, false)
        }
        ActionItem { text:qsTr("Reset processing"); onTriggered:desk.applyProcessing(root.strip, true) }
        ActionItem { text:qsTr("Reset fader to 0 dB"); onTriggered:fader.change(0) }
        ActionItem { text:qsTr("Rename strip"); onTriggered:Qt.callLater(() => { title.forceActiveFocus(); title.selectAll() }) }
        ActionItem { text:qsTr("Hide strip"); enabled:root.canHide; onTriggered:root.hideRequested() }
    }
    signal soundRequested()

    // The names of the processors that are changing this strip's sound.
    readonly property string processors: {
        const v = (name) => desk.values["strip_" + key + "_" + name]
        const used = []
        if (physical) {
            if (v("denoise_on")) used.push(qsTr("Noise"))
            if (v("gate_on")) used.push(qsTr("Gate"))
            if (v("pitch_on")) used.push(qsTr("Pitch"))
            if (v("comp_on")) used.push(qsTr("Comp"))
            if (v("eq_on")) used.push(qsTr("EQ"))
        } else if (v("eq3_low") || v("eq3_mid") || v("eq3_high")) {
            used.push(qsTr("EQ"))
        }
        if (v("limiter_ceiling") < 12) used.push(qsTr("Limit"))
        if (v("mono")) used.push(qsTr("Mono"))
        if (v("pan_x") || v("pan_y")) used.push(qsTr("Pan"))
        if (v("send_reverb")) used.push(qsTr("Reverb"))
        if (v("send_delay")) used.push(qsTr("Echo"))
        return used.length > 2 ? qsTr("%1 in use").arg(used.length) : used.join(" ")
    }

    color: Theme.panel
    radius: 6
    Rectangle { width: parent.width; height: 4; color: root.tint }

    TextInput {
        id: title
        x: 8; y: 12
        width: parent.width - 16
        text: root.label
        color: Theme.ink
        font.pixelSize: Theme.body
        font.weight: Font.DemiBold
        clip: true
        maximumLength: 32
        selectByMouse: true
        activeFocusOnTab: true
        Accessible.name: qsTr("Name of %1").arg(Theme.stripTitles[root.strip])
        onActiveFocusChanged: if (activeFocus) selectAll()
        function done() {
            const typed = text.trim()
            desk.set("strip." + root.key + ".label", typed === Theme.stripTitles[root.strip] ? "" : typed)
            text = Qt.binding(() => root.label)
        }
        onEditingFinished: done()
        Keys.onReturnPressed: { done(); fader.forceActiveFocus() }
        Keys.onEscapePressed: { text = Qt.binding(() => root.label); fader.forceActiveFocus() }
        Rectangle { visible: title.activeFocus; z: -1; anchors.fill: parent; anchors.margins: -3; color: Theme.well; border.color: Theme.ink; radius: 3 }
    }
    DevicePicker {
        id: picker
        visible: root.physical
        x: 6; y: 36
        width: parent.width - 12
        name: qsTr("Device for %1").arg(root.label)
        choices: desk.inputs
        device: root.physical ? desk.values["strip_" + root.key + "_device"] : ""
        onChosen: (node) => desk.set("strip." + root.key + ".device", node)
    }
    Text {
        visible: !root.physical
        x: 8; y: 36
        width: parent.width - 14
        height: 26
        verticalAlignment: Text.AlignVCenter
        text: "Eightbus V" + (root.strip - 4)
        color: Theme.quiet
        font.pixelSize: Theme.small
    }
    Key {
        id: soundKey
        x: 6; y: 67
        width: parent.width - 12
        text: root.processors || qsTr("Sound")
        name: qsTr("Sound settings for %1").arg(root.label) + (root.processors ? ", " + root.processors : "")
        accent: root.processors !== ""
        tint: Theme.busInk
        on: root.selected
        onToggled: root.soundRequested()
    }
    Item {
        id: levels
        x: (parent.width - width) / 2; y: 116
        width: Math.min(104, parent.width - 16)
        height: parent.height - y - 62
        Rectangle {
            y: -18; width: 39; height: 14; radius: 3
            color: meter.clipped ? meter.red : Theme.well
            Text {
                anchors.centerIn: parent
                text: meter.clipped ? qsTr("CLIP") : meter.peak <= -100 ? "—" : meter.peak.toFixed(1)
                color: meter.clipped ? Theme.well : meter.peak >= -6 ? meter.amber : Theme.quiet
                font.family: Theme.mono; font.pixelSize: 10; font.bold: true
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Reset %1 peak").arg(root.label)
            Accessible.onPressAction: meter.reset()
            MouseArea { anchors.fill: parent; onClicked: meter.reset() }
        }
        Repeater {
            model: root.physical ? [12, 6, 0, -6, -12, -18, -24, -36, -48] : []
            Text {
                required property int modelData
                x: 13; width: 23
                y: meter.y + (1 - Theme.toPosition(modelData)) * meter.height - height / 2
                horizontalAlignment: Text.AlignRight
                text: (modelData > 0 ? "+" : "") + modelData
                color: modelData === 0 ? Theme.ink : Theme.quiet
                font.pixelSize: 9
            }
        }
        Meter {
            id: meter
            frame: desk.meterTick
            online: desk.running && desk.audio
            width: root.physical ? 13 : 39
            height: parent.height - 14
            y: 7
            channels: root.physical ? 2 : 8
            level: (c) => desk.strip(root.strip, c, true, desk.meterTick)
            ghost: (c) => desk.strip(root.strip, c, false, desk.meterTick)
        }
        Fader {
            id: fader
            anchors.right: parent.right
            width: 34
            height: parent.height
            tint: root.tint
            name: qsTr("%1 level").arg(root.label)
            value: desk.values["strip_" + root.key + "_gain"]
            onMoved: (db) => desk.set("strip." + root.key + ".gain", db)
            onSideways: (step) => root.sideways(step)
        }
    }
    GainReadout {
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - 57
        fader: root.fader
    }
    Row {
        x: 6
        y: parent.height - 32
        spacing: 4
        Key {
            width: (root.width - 16) / 2
            lightBar: true
            text: qsTr("Mute"); name: qsTr("Mute %1").arg(root.label)
            on: root.muted
            onToggled: desk.set("strip." + root.key + ".mute", !root.muted)
        }
        Key {
            width: (root.width - 16) / 2
            lightBar: true
            text: qsTr("Solo"); name: qsTr("Solo %1").arg(root.label)
            tint: Theme.solo
            on: root.soloed
            onToggled: desk.set("strip." + root.key + ".solo", !root.soloed)
        }
    }
}
