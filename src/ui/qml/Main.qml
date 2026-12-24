import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic as Controls
import "."

Window {
    id: window
    property var desktop: null
    property bool restoreMaximised: false
    function presentMixer() {
        if (!visible || visibility === Window.Minimized) {
            if (restoreMaximised) showMaximized()
            else showNormal()
        }
        const target = preferences.visible ? preferences : window
        target.raise()
        target.requestActivate()
    }
    onVisibilityChanged: (visibility) => {
        if (visibility === Window.Maximized) restoreMaximised = true
        if (visibility === Window.Windowed) restoreMaximised = false
    }
    width: 1280
    height: 720
    minimumWidth: 800
    minimumHeight: 500
    Component.onCompleted: {
        width = Math.max(minimumWidth, Math.min(layoutPanel.normalWidth, Screen.desktopAvailableWidth || 1280))
        height = Math.max(minimumHeight, Math.min(layoutPanel.normalHeight, Screen.desktopAvailableHeight || 720))
        ready = true
        if (Qt.application.arguments.includes("--login") && desk.preferences.minimise)
            Qt.callLater(() => {
                if (window.desktop && window.desktop.canHide()) window.hide()
                else window.showMinimized()
            })
    }
    property bool ready: false
    Binding { target: Theme; property: "wheelStep"; value: desk.preferences.wheel / 10 }
    Binding { target: Theme; property: "fineStep"; value: desk.preferences.fine / 10 }
    Binding { target: Theme; property: "holdFrames"; value: Math.round(desk.preferences.hold * 0.03) }
    Binding { target: Theme; property: "clipFrames"; value: desk.preferences.clip * 30 }
    Preferences {
        id: preferences
        transientParent: window
        onOpenPanel: (panel) => {
            if (window.selected !== panel) window.openSound(panel, panel === "layout" ? layoutKey : coloursKey)
        }
    }
    function openPreferences() {
        if (stopDialog.visible) return
        presentMixer()
        preferences.show()
        preferences.requestActivate()
    }
    function requestPower(restart) {
        if (!desk.running || desk.restarting || stopDialog.visible) return
        if (!restart && !desk.preferences.confirmStop && !(desk.extras.recorder || {}).on) {
            desk.stopMixer()
            return
        }
        preferences.hide()
        presentMixer()
        stopDialog.restart = restart
        stopDialog.open()
    }
    Shortcut { sequence: "Ctrl+,"; onActivated: openPreferences() }
    Controls.Popup {
        id: stopDialog
        property bool restart: false
        objectName: "stopDialog"
        anchors.centerIn: parent
        width: 390; height: 142; padding: 16
        modal: true; focus: true
        onOpened: keepRunning.forceActiveFocus()
        background: Rectangle { color: Theme.panel; radius: 7; border.color: Theme.line }
        contentItem: Item {
            Text { text: stopDialog.restart ? qsTr("Restart the mixer?") : qsTr("Stop the mixer?"); color: Theme.ink; font.bold: true; font.pixelSize: Theme.title }
            Text {
                y: 31; width: parent.width; wrapMode: Text.WordWrap
                color: Theme.quiet; font.pixelSize: Theme.body
                text: (desk.extras.recorder || {}).on ? qsTr("Recording will stop. Apps using Eightbus will lose their audio devices.")
                     : stopDialog.restart ? qsTr("Audio will cut out briefly. Some apps may need to reconnect to their Eightbus devices.")
                     : qsTr("Apps using Eightbus will lose their audio devices. Close the window instead to keep mixing.")
            }
            Row {
                anchors.right: parent.right; anchors.bottom: parent.bottom; spacing: 8
                Key { id: keepRunning; text: qsTr("Cancel"); onToggled: stopDialog.close() }
                Key {
                    objectName: "confirmStop"
                    text: stopDialog.restart ? qsTr("Restart mixer") : qsTr("Stop mixer"); on: true
                    onToggled: {
                        stopDialog.close()
                        if (stopDialog.restart) desk.restartMixer()
                        else desk.stopMixer()
                    }
                }
            }
        }
    }
    Connections {
        target: desk
        function onRunningChanged() { if (!desk.running) stopDialog.close() }
    }
    function rememberSize() {
        if (!ready || visibility !== Window.Windowed) return
        layoutPanel.normalWidth = width
        layoutPanel.normalHeight = height
        layoutPanel.save()
    }
    Timer { id: resized; interval: 400; onTriggered: window.rememberSize() }
    onWidthChanged: if (ready) resized.restart()
    onHeightChanged: if (ready) resized.restart()
    onClosing: (event) => {
        header.forceActiveFocus()
        rememberSize()
        if (desktop && desktop.canHide()) {
            event.accepted = false
            stopDialog.close()
            preferences.hide()
            window.hide()
        }
    }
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
        if (owner === "layout") layoutPanel.forceActiveFocus(Qt.TabFocusReason)
        else if (owner === "colours") colours.forceActiveFocus(Qt.TabFocusReason)
        else sound.forceActiveFocus(Qt.TabFocusReason)
    }
    function closeSound() {
        selected = ""
        if (cameFrom) cameFrom.forceActiveFocus(Qt.TabFocusReason)
    }

    readonly property real edge: 12
    readonly property bool compact: !layoutPanel.apps && selected === ""
    readonly property real busWidth: compact ? 288 : 500
    readonly property real gridWidth: surface.width - busWidth - edge * 3
    readonly property real step: (gridWidth + 6) / layoutPanel.strips.length
    readonly property real gridRow: Math.min(54, Math.max(34, (surface.height - 80) * 0.42 / 8))
    function moveFader(index, by) {
        const shown = layoutPanel.strips
        const next = shown[(shown.indexOf(index) + by + shown.length) % shown.length]
        stripRepeater.itemAt(next).fader.forceActiveFocus(Qt.TabFocusReason)
    }

    Item {
        id: surface
        transformOrigin: Item.TopLeft
        readonly property real fitWidth: Math.max(980, window.busWidth + 30 + 93.75 * layoutPanel.strips.length)
        readonly property real fitHeight: 444 + 34 * layoutPanel.buses.length
        scale: Math.min(desk.preferences.scale / 100, window.width / fitWidth, window.height / fitHeight)
        width: window.width / scale
        height: window.height / scale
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
                    canHide: layoutPanel.strips.length > 1
                    onHideRequested: {
                        if (selected) window.closeSound()
                        window.moveFader(index, 1)
                        layoutPanel.toggle(true, index)
                    }
                    tint: colours.current[index]
                    objectName: "strip" + index
                    readonly property int slotIndex: layoutPanel.strips.indexOf(index)
                    visible: slotIndex >= 0
                    x: slotIndex * window.step
                    width: window.step - 6
                    height: strips.height
                    selected: window.selected === "strip." + key
                    onSoundRequested: window.openSound("strip." + key, soundKey)
                    onSideways: (by) => window.moveFader(index, by)
                }
            }
        }
        RouteGrid {
            stripColours: colours.current
            id: grid
            shownStrips: layoutPanel.strips
            shownBuses: layoutPanel.buses
            busNames: layoutPanel.names
            objectName: "grid"
            x: window.edge
            y: surface.height - height - 10
            width: window.gridWidth + window.edge
            height: rowHeight * layoutPanel.buses.length
            rowHeight: window.gridRow
            columnStep: window.step
            columnWidth: window.step - 6
            opacity: strips.opacity
            enabled: desk.running
        }
        AppPanel {
            stripColours: colours.current
            id: appPanel
            readonly property bool watching: visible && window.visibility !== Window.Minimized && !showSaved && desk.preferences.appPeaks === 1
            onWatchingChanged: desk.watchApps(watching)
            Component.onCompleted: desk.watchApps(watching)
            canDrop: layoutPanel.strips.some(i => i >= 5)
            dropPlace: dropLayer.over < 0 ? "" : Theme.strips[dropLayer.over]
            objectName: "appPanel"
            visible: window.selected === "" && layoutPanel.apps
            x: surface.width - window.busWidth - window.edge
            y: strips.y
            width: 500
            height: strips.height
            opacity: strips.opacity
            enabled: desk.running
        }
        Rectangle {
            visible: window.compact
            x: appPanel.x; y: strips.y; height: strips.height; width: window.busWidth
            radius: 6; color: Theme.panel
            Text { x:12; y:13; text:qsTr("Outputs"); color:Theme.ink; font.bold:true; font.pixelSize:Theme.body }
            Repeater {
                model: 8
                Item {
                    id: target
                    required property int index
                    readonly property string key: Theme.buses[index]
                    readonly property int place: layoutPanel.buses.indexOf(index)
                    visible: place >= 0
                    enabled: desk.running
                    x:12; y:44 + 41 * place; width:parent.width - 24; height:32
                    Text { width:102; anchors.verticalCenter:parent.verticalCenter; elide:Text.ElideRight
                        textFormat:Text.PlainText; color:Theme.ink; font.pixelSize:Theme.small
                        text:target.key + "  " + layoutPanel.names[target.index] }
                    DevicePicker {
                        x:106; width:parent.width - x; visible:target.index < 5
                        name:qsTr("Device for bus %1").arg(target.key)
                        choices:desk.outputs
                        device:target.index < 5 ? desk.values["bus_" + target.key + "_device"] : ""
                        onChosen:(node) => desk.set("bus." + target.key + ".device", node)
                    }
                    Text { x:112; visible:target.index >= 5; anchors.verticalCenter:parent.verticalCenter
                        text:"Eightbus " + target.key; color:Theme.quiet; font.pixelSize:Theme.small }
                }
            }
        }
        LayoutPanel {
            id: layoutPanel
            objectName: "layoutPanel"
            visible: window.selected === "layout"
            x: appPanel.x; y: appPanel.y
            width: appPanel.width; height: appPanel.height
            onClosed: window.closeSound()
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
            visible: window.selected !== "" && !colours.visible && !layoutPanel.visible
            owner: visible ? window.selected : ""
            x: appPanel.x
            y: appPanel.y
            width: appPanel.width
            height: appPanel.height
            opacity: strips.opacity
            enabled: desk.running
            onClosed: window.closeSound()
        }
        Column {
            x: surface.width - window.busWidth - window.edge
            y: grid.y
            opacity: strips.opacity
            enabled: desk.running
            Repeater {
                model: 8
                BusControls {
                    required property int index
                    bus: index
                    visible: layoutPanel.buses.includes(index)
                    nickname: layoutPanel.names[index]
                    compact: window.compact
                    objectName: "bus" + index
                    width: window.busWidth
                    height: window.gridRow
                    selected: window.selected === "bus." + key
                    onSoundRequested: window.openSound("bus." + key, soundKey)
                }
            }
        }
        // While an app is dragged: the strips it can go to light up, the others step back.
        DropLayer {
            id: dropLayer
            objectName: "dropLayer"
            anchors.fill: parent
            z: 1
            panel: appPanel
            strips: strips
            shown: layoutPanel.strips
            step: window.step
        }
        Shortcut { sequence: "Escape"; enabled: appPanel.dragged !== null; onActivated: appPanel.cancelDrag() }
        // Last, so that Tab does not start on the button that stops all sound.
        Item {
            id: header
            x: window.edge
            width: parent.width - window.edge * 2
            height: 48
            Image {
                anchors.verticalCenter: parent.verticalCenter
                width: 28; height: 28; sourceSize: Qt.size(64,64)
                source: "qrc:/eightbus/eightbus.svg"
            }
            Text { x: 35; anchors.verticalCenter: parent.verticalCenter; text: "Eightbus"; color: Theme.ink; font.pixelSize: Theme.title; font.weight: Font.DemiBold }
            Rectangle {
                visible: desk.soloActive
                x: 128
                anchors.verticalCenter: parent.verticalCenter
                width: soloText.implicitWidth + 20; height: 26; radius: 4
                color: Theme.solo
                Text { id: soloText; anchors.centerIn: parent; text: qsTr("Solo active"); color: Theme.well; font.pixelSize: Theme.small; font.weight: Font.Bold }
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 7
                // Always in sight, so that nobody records by accident.
                Key {
                    objectName: "recording"
                    visible: (desk.extras.recorder || {}).on === true
                    on: true
                    text: qsTr("Recording %1").arg(Theme.clock((desk.extras.recorder || {}).seconds))
                    name: qsTr("Recording. Show the recorder")
                    onToggled: { if (window.selected !== "extras") window.openSound("extras", extrasKey); sound.page = 1 }
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                    Rectangle {
                        width: 7; height: 7; radius: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: desk.problem || !desk.running ? Theme.alarm : !desk.audio ? Theme.solo : "#56d58a"
                    }
                    Text {
                        objectName: "status"
                        text: desk.problem ? qsTr("Error") : !desk.running ? qsTr("Mixer stopped")
                            : !desk.audio ? qsTr("Waiting") : qsTr("Running")
                        color: Theme.quiet; font.pixelSize: Theme.small
                    }
                    HoverHandler { id: statusHover }
                    Controls.ToolTip.visible: statusHover.hovered
                    Controls.ToolTip.text: desk.problem || (!desk.running ? qsTr("The mixer is stopped.")
                        : !desk.audio ? qsTr("Waiting for PipeWire.") : qsTr("Sound continues when you close this window."))
                }
                Key {
                    objectName: "appsKey"
                    text: qsTr("Apps")
                    name: qsTr("Show application volumes")
                    on: layoutPanel.apps
                    tint: Theme.busInk
                    onToggled: {
                        if (window.selected !== "") { window.selected = ""; if (!layoutPanel.apps) layoutPanel.toggleApps() }
                        else layoutPanel.toggleApps()
                    }
                }
                Key {
                    id: layoutKey
                    objectName: "layoutKey"
                    text: layoutPanel.hidden ? qsTr("Layout · %1 hidden").arg(layoutPanel.hidden) : qsTr("Layout")
                    tint: Theme.busInk
                    accent: true
                    on: layoutPanel.visible
                    onToggled: window.openSound("layout", layoutKey)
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
                    objectName: "settingsKey"
                    text: qsTr("Settings")
                    accent: true
                    onToggled: preferences.show()
                }
                Key {
                    objectName: "power"
                    enabled: !desk.restarting
                    text: desk.restarting ? qsTr("Restarting…") : desk.running ? qsTr("Stop mixer") : qsTr("Start mixer")
                    tint: Theme.solo
                    on: !desk.running
                    Accessible.role: Accessible.Button
                    onToggled: {
                        if (!desk.running) desk.startMixer()
                        else window.requestPower(false)
                    }
                }
            }
        }
    }
}
