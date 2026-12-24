import QtQuick
import QtQuick.Window
import "."

Window {
    id: window
    width: 1280
    height: 720
    minimumWidth: 1280
    minimumHeight: 720
    visible: true
    title: "Eightbus"
    color: Theme.ground

    // Whose sound settings are open: "strip.in1", "bus.A1", "effects", "extras" or nothing.
    property string selected: ""
    property Item cameFrom: null
    function openSound(owner, key) {
        if (selected === owner) return closeSound()
        cameFrom = key
        selected = owner
        if (owner === "colours") colours.forceActiveFocus(Qt.TabFocusReason)
        else sound.forceActiveFocus(Qt.TabFocusReason)
    }
    function closeSound() {
        selected = ""
        if (cameFrom) cameFrom.forceActiveFocus(Qt.TabFocusReason)
    }

    readonly property real edge: 12
    readonly property real busWidth: 500
    readonly property real gridWidth: width - busWidth - edge * 3
    readonly property real step: (gridWidth + 6) / 8
    readonly property real gridRow: Math.max(34, (height - 56 - 12 - 12) * 0.42 / 8)

    Item {
        id: strips
        x: window.edge
        y: header.height
        width: window.gridWidth
        height: grid.y - y - 4
        opacity: desk.running ? 1 : 0.45
        enabled: desk.running
        Repeater {
            id: stripRepeater
            model: 8
            Strip {
                required property int index
                strip: index
                tint: colours.current[index]
                objectName: "strip" + index
                x: index * window.step
                width: window.step - 6
                height: strips.height
                selected: window.selected === "strip." + key
                onSoundRequested: window.openSound("strip." + key, soundKey)
                onSideways: (by) => stripRepeater.itemAt((index + by + 8) % 8).fader.forceActiveFocus(Qt.TabFocusReason)
            }
        }
    }
    RouteGrid {
        stripColours: colours.current
        id: grid
        objectName: "grid"
        x: window.edge
        y: window.height - height - 10
        width: window.gridWidth + window.edge
        height: rowHeight * 8
        rowHeight: window.gridRow
        columnStep: window.step
        columnWidth: window.step - 6
        opacity: strips.opacity
        enabled: desk.running
    }
    AppPanel {
        stripColours: colours.current
        id: appPanel
        visible: window.selected === ""
        x: window.width - window.busWidth - window.edge
        y: strips.y
        width: window.busWidth
        height: strips.height
        opacity: strips.opacity
        enabled: desk.running
    }
    Colours {
        id: colours
        objectName: "colours"
        visible: window.selected === "colours"
        x: appPanel.x; y: appPanel.y
        width: appPanel.width; height: appPanel.height
        onClosed: window.closeSound()
    }
    SoundPanel {
        stripColours: colours.current
        id: sound
        objectName: "sound"
        visible: window.selected !== "" && !colours.visible
        owner: colours.visible ? "" : window.selected
        x: appPanel.x
        y: appPanel.y
        width: appPanel.width
        height: appPanel.height
        opacity: strips.opacity
        enabled: desk.running
        onClosed: window.closeSound()
    }
    Column {
        x: window.width - window.busWidth - window.edge
        y: grid.y
        opacity: strips.opacity
        enabled: desk.running
        Repeater {
            model: 8
            BusControls {
                required property int index
                bus: index
                objectName: "bus" + index
                width: window.busWidth
                height: window.gridRow
                selected: window.selected === "bus." + key
                onSoundRequested: window.openSound("bus." + key, soundKey)
            }
        }
    }
    // Last, so that Tab does not start on the button that stops all sound.
    Item {
        id: header
        x: window.edge
        width: parent.width - window.edge * 2
        height: 48
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Eightbus"; color: Theme.ink; font.pixelSize: Theme.title; font.weight: Font.DemiBold }
        Rectangle {
            visible: desk.soloActive
            x: 110
            anchors.verticalCenter: parent.verticalCenter
            width: soloText.implicitWidth + 20; height: 26; radius: 4
            color: Theme.solo
            Text { id: soloText; anchors.centerIn: parent; text: qsTr("Solo is on, so other strips are silent everywhere"); color: Theme.well; font.pixelSize: Theme.small; font.weight: Font.Bold }
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            // Always in sight, so that nobody records by accident.
            Key {
                objectName: "recording"
                visible: (desk.extras.recorder || {}).on === true
                on: true
                text: qsTr("Recording %1").arg(Theme.clock((desk.extras.recorder || {}).seconds))
                name: qsTr("Recording. Show the recorder")
                onToggled: { if (window.selected !== "extras") window.openSound("extras", extrasKey); sound.page = 1 }
            }
            Text {
                objectName: "status"
                anchors.verticalCenter: parent.verticalCenter
                text: desk.problem !== "" ? desk.problem
                    : !desk.running ? qsTr("The mixer is stopped.")
                    : !desk.audio ? qsTr("Waiting for PipeWire.")
                    : qsTr("Running. Sound continues when you close this window.")
                color: desk.problem !== "" || !desk.running || !desk.audio ? Theme.alarm : Theme.quiet
                font.pixelSize: Theme.small
            }
            Key {
                id: coloursKey
                objectName: "coloursKey"
                text: qsTr("Colours")
                tint: Theme.busInk
                accent: true
                on: colours.visible
                onToggled: window.openSound("colours", coloursKey)
            }
            Key {
                id: effectsKey
                objectName: "effects"
                text: qsTr("Effects")
                name: qsTr("Reverb and echo settings")
                accent: true
                tint: Theme.busInk
                enabled: desk.running
                opacity: strips.opacity
                on: window.selected === "effects"
                onToggled: window.openSound("effects", effectsKey)
            }
            Key {
                id: extrasKey
                objectName: "extras"
                text: qsTr("Extras")
                name: qsTr("Scenes, recorder, network, MIDI and hotkeys")
                accent: true
                tint: Theme.busInk
                enabled: desk.running
                opacity: strips.opacity
                on: window.selected === "extras"
                onToggled: window.openSound("extras", extrasKey)
            }
            Key {
                objectName: "power"
                text: desk.running ? qsTr("Stop mixer") : qsTr("Start mixer")
                tint: Theme.solo
                on: !desk.running
                Accessible.role: Accessible.Button
                onToggled: desk.running ? desk.stopMixer() : desk.startMixer()
            }
        }
    }
}
