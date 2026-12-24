import QtQuick
import QtQuick.Controls.Basic as Controls
import "."

// The patch field: strips come down the columns, buses leave along the rows. A plug joins them.
// One Tab stop. Arrows move, Space plugs, + and - set the route's own gain, 0 resets it.
FocusScope {
    id: root
    required property var stripColours
    property real columnStep: 92
    property real columnWidth: 86
    property real rowHeight: 34
    property int column: 5
    property int row: 0
    // Store actual strip and bus IDs even while some rows or columns are hidden.
    property var shownStrips: [0,1,2,3,4,5,6,7]
    property var shownBuses: [0,1,2,3,4,5,6,7]
    property var busNames: []
    function move(list, current, by) {
        return list[Math.max(0, Math.min(list.length - 1, list.indexOf(current) + by))]
    }
    function syncSelection() {
        hovered = -1
        if (editor && editor.visible) editor.close()
        if (!shownStrips.includes(column)) column = shownStrips[0]
        if (!shownBuses.includes(row)) row = shownBuses[0]
    }
    onShownStripsChanged: syncSelection()
    onShownBusesChanged: syncSelection()
    Component.onCompleted: syncSelection()

    implicitHeight: rowHeight * shownBuses.length
    activeFocusOnTab: true

    function on(s, b) { return desk.values["strip_" + Theme.strips[s] + "_route_" + Theme.buses[b] + "_on"] === true }
    function gain(s, b) { return desk.values["strip_" + Theme.strips[s] + "_route_" + Theme.buses[b] + "_gain"] }
    function toggle(s, b) { desk.set("strip." + Theme.strips[s] + ".route." + Theme.buses[b] + ".on", !on(s, b)) }
    function setGain(s, b, db) { desk.set("strip." + Theme.strips[s] + ".route." + Theme.buses[b] + ".gain", Math.max(-60, Math.min(12, Math.round(db * 10) / 10))) }

    property int hovered: -1
    readonly property int selected: editor.visible ? row * 8 + column :
        hovered >= 0 ? hovered : activeFocus ? row * 8 + column : -1
    readonly property int sourceIndex: selected % 8
    readonly property int busIndex: Math.floor(selected / 8)
    readonly property color accent: stripColours[sourceIndex] || Theme.line

    function source(s) {
        return desk.values["strip_" + Theme.strips[s] + "_label"] || Theme.stripTitles[s]
    }
    function destination(b) {
        const key = Theme.buses[b]
        if (busNames[b]) return key + " · " + busNames[b]
        if (b >= 5) return key + " · Eightbus " + key
        const device = desk.values["bus_" + key + "_device"]
        const output = desk.outputs.find(d => d.name === device)
        return key + " · " + (output ? output.description : device ? qsTr("Unplugged") : qsTr("No device"))
    }
    function stripReason(s) {
        const key = "strip_" + Theme.strips[s]
        if (desk.values[key + "_mute"]) return qsTr("Strip muted")
        if (desk.soloActive && !desk.values[key + "_solo"]) return qsTr("Excluded by solo")
        return desk.values[key + "_gain"] <= -60 ? qsTr("Strip level off") : ""
    }
    function busReason(b) {
        const key = "bus_" + Theme.buses[b]
        if (desk.values[key + "_mute"]) return qsTr("Bus muted")
        return desk.values[key + "_gain"] <= -60 ? qsTr("Bus level off") : ""
    }
    function reason(s, b) {
        return stripReason(s) || busReason(b) || (gain(s, b) <= -60 ? qsTr("Route level off") : "")
    }
    function describe(s, b) {
        const db = gain(s, b)
        const state = !on(s, b) ? qsTr("Disconnected") : reason(s, b) || qsTr("Connected")
        return state + "   ·   " + (db <= -60 ? qsTr("Off") : Theme.dbText(db) + " dB")
    }
    function editGain() {
        input.text = gain(column, row).toFixed(1)
        editor.open()
    }
    onEnabledChanged: if (!enabled) { hovered = -1; editor.close() }
    onHoveredChanged: { tip.visible = false; delay.restart() }
    Timer {
        id: delay
        interval: 420
        onTriggered: tip.visible = root.hovered >= 0 && !editor.visible
    }

    Keys.onPressed: (event) => {
        if (editor.visible) return
        hovered = -1
        event.accepted = true
        if (event.key === Qt.Key_F2) editGain()
        else if (event.key === Qt.Key_Left) column = move(shownStrips, column, -1)
        else if (event.key === Qt.Key_Right) column = move(shownStrips, column, 1)
        else if (event.key === Qt.Key_Up) row = move(shownBuses, row, -1)
        else if (event.key === Qt.Key_Down) row = move(shownBuses, row, 1)
        else if (event.key === Qt.Key_Space || event.key === Qt.Key_Return) toggle(column, row)
        else if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) setGain(column, row, gain(column, row) + 1)
        else if (event.key === Qt.Key_Minus) setGain(column, row, gain(column, row) - 1)
        else if (event.key === Qt.Key_0) setGain(column, row, 0)
        else event.accepted = false
    }

    Rectangle {
        visible: root.selected >= 0
        x: root.shownStrips.indexOf(root.sourceIndex) * root.columnStep
        width: root.columnWidth; height: parent.height
        radius: 5; color: root.accent; opacity: 0.09
    }
    Rectangle {
        visible: root.selected >= 0
        y: root.shownBuses.indexOf(root.busIndex) * root.rowHeight
        width: parent.width; height: root.rowHeight
        radius: 5; color: root.accent; opacity: 0.10
    }
    Repeater { // rows
        model: 8
        Item {
            id: line
            required property int index
            readonly property int first: {
                for (let s = 0; s < root.shownStrips.length; ++s) if (root.on(root.shownStrips[s], index)) return s
                return -1
            }
            visible: root.shownBuses.includes(index)
            y: root.shownBuses.indexOf(index) * root.rowHeight
            width: root.width
            height: root.rowHeight
            Rectangle { // the bus, drawn from its first plug to its controls
                visible: line.first >= 0
                x: line.first * root.columnStep + root.columnWidth / 2
                width: parent.width - x - 8
                height: 2
                anchors.verticalCenter: parent.verticalCenter
                color: root.busIndex === line.index ? Theme.quiet : Theme.line
                opacity: root.busReason(line.index) ? 0.46 : 1
            }
            Rectangle { visible: line.index === root.shownBuses.find(b => b >= 5); width: parent.width; height: 1; color: Theme.line }
        }
    }
    Repeater { // cables
        model: 8
        Rectangle {
            required property int index
            readonly property int last: {
                for (let b = root.shownBuses.length - 1; b >= 0; --b) if (root.on(index, root.shownBuses[b])) return b
                return -1
            }
            visible: last >= 0 && root.shownStrips.includes(index)
            x: root.shownStrips.indexOf(index) * root.columnStep + root.columnWidth / 2 - 1.5
            width: 3
            height: (last + 0.5) * root.rowHeight
            color: root.stripColours[index]
            opacity: root.stripReason(index) ? 0.3 : 1
            Rectangle {
                visible: root.sourceIndex === parent.index
                anchors.centerIn: parent
                width: 9; height: parent.height
                color: parent.color; opacity: 0.14
            }
        }
    }
    Repeater { // sockets
        model: 64
        Item {
            id: cell
            required property int index
            readonly property int s: index % 8
            readonly property int b: Math.floor(index / 8)
            readonly property bool plugged: root.on(s, b)
            readonly property real db: root.gain(s, b)
            readonly property bool current: root.selected === index
            readonly property bool silent: plugged && root.reason(s, b) !== ""
            readonly property color tint: root.stripColours[s]
            visible: root.shownStrips.includes(s) && root.shownBuses.includes(b)
            x: root.shownStrips.indexOf(s) * root.columnStep
            y: root.shownBuses.indexOf(b) * root.rowHeight
            width: root.columnWidth
            height: root.rowHeight
            Accessible.role: Accessible.CheckBox
            Accessible.name: qsTr("%1 to %2").arg(desk.values["strip_" + Theme.strips[s] + "_label"] || Theme.stripTitles[s]).arg(Theme.buses[b])
            Accessible.description: root.describe(s, b)
            Accessible.onPressAction: root.toggle(s, b)
            Accessible.checkable: true
            Accessible.checked: plugged
            Accessible.focusable: true
            Accessible.focused: root.activeFocus && root.column === s && root.row === b
            Rectangle {
                anchors.centerIn: parent
                visible: cell.plugged && !cell.silent
                width: cell.current ? 30 : 26; height: width; radius: width / 2
                color: cell.tint; opacity: cell.current ? 0.25 : 0.13
            }
            Rectangle {
                anchors.centerIn: parent
                width: cell.plugged || cell.current ? 20 : 16
                height: width; radius: width / 2
                color: cell.plugged && !cell.silent ? cell.tint : Theme.well
                border.width: cell.plugged || cell.current ? 2 : 1
                border.color: cell.current ? Theme.ink : cell.silent ? cell.tint :
                    cell.plugged ? (cell.tint.hslLightness < 0.18 ? Theme.quiet : Theme.ground) : "#48505c"
                Rectangle {
                    visible: cell.plugged
                    anchors.centerIn: parent
                    width: cell.silent ? 13 : 6; height: cell.silent ? 2 : 6
                    rotation: cell.silent ? -45 : 0; radius: 3
                    color: cell.silent || cell.tint.hslLightness < 0.28 ? Theme.ink : Theme.well
                }
            }
            Rectangle {
                visible: cell.plugged && cell.db !== 0
                x: parent.width / 2 + 11
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(36, parent.width / 2 - 10); height: 15
                color: Theme.ground
                Text { id: amount; font.family: Theme.mono; anchors.centerIn: parent; width: parent.width; horizontalAlignment: Text.AlignHCenter; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9; text: Theme.dbText(cell.db); color: Theme.ink; font.pixelSize: Theme.small }
            }
            MouseArea {
                id: hover
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onEntered: root.hovered = cell.index
                onPositionChanged: root.hovered = cell.index
                onExited: if (root.hovered === cell.index) root.hovered = -1
                onClicked: (mouse) => {
                    root.column = cell.s
                    root.row = cell.b
                    root.forceActiveFocus(Qt.MouseFocusReason)
                    if (mouse.button === Qt.RightButton) root.editGain()
                    else root.toggle(cell.s, cell.b)
                }
                onWheel: (wheel) => {
                    if (cell.plugged && wheel.angleDelta.y !== 0)
                        root.setGain(cell.s, cell.b, cell.db + (wheel.angleDelta.y > 0 ? 1 : -1))
                }
            }
        }
    }
    Rectangle {
        id: tip
        visible: false
        x: Math.max(0, Math.min(root.width - width, root.shownStrips.indexOf(root.sourceIndex) * root.columnStep + root.columnWidth / 2 - width / 2))
        y: root.shownBuses.indexOf(root.busIndex) * root.rowHeight - height - 2
        width: 276; height: 52; radius: 6
        color: Theme.well; border.color: Theme.line
        Text {
            x: 10; y: 7; width: parent.width - 20
            textFormat: Text.PlainText; elide: Text.ElideMiddle
            text: root.selected < 0 ? "" : root.source(root.sourceIndex) + "  →  " + root.destination(root.busIndex)
            font.pixelSize: Theme.body; font.bold: true; color: Theme.ink
        }
        Text {
            x: 10; y: 29
            text: root.selected < 0 ? "" : root.describe(root.sourceIndex, root.busIndex) + qsTr("   ·   Right-click to edit")
            font.pixelSize: Theme.small; color: Theme.quiet
        }
    }
    Controls.Popup {
        id: editor
        objectName: "routeEditor"
        width: 278; height: 120; padding: 12
        x: Math.max(0, Math.min(root.width - width, root.shownStrips.indexOf(root.column) * root.columnStep + root.columnWidth / 2 - width / 2))
        y: root.shownBuses.indexOf(root.row) * root.rowHeight - height - 2
        modal: true; dim: false; focus: true
        closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside
        onOpened: { tip.visible = false; input.forceActiveFocus(); input.selectAll() }
        onClosed: if (root.enabled) root.forceActiveFocus(Qt.OtherFocusReason)
        background: Rectangle { radius: 7; color: Theme.panel; border.color: Theme.line }
        function save() {
            if (!input.valid) { input.forceActiveFocus(); input.selectAll(); return }
            root.setGain(root.column, root.row, input.db)
            close()
        }
        contentItem: Item {
            Text {
                width: parent.width; elide: Text.ElideMiddle; textFormat: Text.PlainText
                text: root.source(root.column) + "  →  " + root.destination(root.row)
                font.pixelSize: Theme.body; font.bold: true; color: Theme.ink
            }
            Rectangle {
                y: 26; width: 98; height: 30; radius: 4; color: Theme.well
                border.color: !input.valid ? Theme.alarm : input.activeFocus ? Theme.ink : Theme.line
                TextInput {
                    id: input
                    objectName: "routeGain"
                    font.family: Theme.mono
                    readonly property real db: Number(text.replace(",", "."))
                    readonly property bool valid: /^[+-]?(?:[0-9]+(?:[.,][0-9]?)?|[.,][0-9])$/.test(text) && db >= -60 && db <= 12
                    x: 8; width: 60; anchors.verticalCenter: parent.verticalCenter
                    selectByMouse: true; activeFocusOnTab: true; maximumLength: 7
                    color: Theme.ink; font.pixelSize: Theme.body; clip: true
                    Accessible.name: qsTr("Route gain in decibels")
                    onAccepted: editor.save()
                }
                Text { x: 72; anchors.verticalCenter: parent.verticalCenter; text: "dB"; color: Theme.quiet; font.pixelSize: Theme.small }
            }
            Text {
                x: 108; y: 34
                text: input.valid ? qsTr("−60 (off) to +12 dB") : qsTr("−60 to +12, one decimal")
                font.pixelSize: Theme.small; color: input.valid ? Theme.quiet : Theme.alarm
            }
            Key { y: 70; text: qsTr("0 dB"); onToggled: { input.text = "0.0"; input.forceActiveFocus(); input.selectAll() } }
            Row {
                y: 70; anchors.right: parent.right; spacing: 8
                Key { text: qsTr("Cancel"); onToggled: editor.close() }
                Key { text: qsTr("Apply"); accent: true; enabled: input.valid; opacity: enabled ? 1 : 0.4; onToggled: editor.save() }
            }
        }
    }
}
