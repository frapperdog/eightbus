import QtQuick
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
    readonly property int stripCount: 8

    implicitHeight: rowHeight * 8
    activeFocusOnTab: true

    function on(s, b) { return desk.values["strip_" + Theme.strips[s] + "_route_" + Theme.buses[b] + "_on"] === true }
    function gain(s, b) { return desk.values["strip_" + Theme.strips[s] + "_route_" + Theme.buses[b] + "_gain"] }
    function toggle(s, b) { desk.set("strip." + Theme.strips[s] + ".route." + Theme.buses[b] + ".on", !on(s, b)) }
    function setGain(s, b, db) { desk.set("strip." + Theme.strips[s] + ".route." + Theme.buses[b] + ".gain", Math.max(-60, Math.min(12, Math.round(db * 10) / 10))) }

    Keys.onPressed: (event) => {
        event.accepted = true
        if (event.key === Qt.Key_Left) column = Math.max(0, column - 1)
        else if (event.key === Qt.Key_Right) column = Math.min(7, column + 1)
        else if (event.key === Qt.Key_Up) row = Math.max(0, row - 1)
        else if (event.key === Qt.Key_Down) row = Math.min(7, row + 1)
        else if (event.key === Qt.Key_Space || event.key === Qt.Key_Return) toggle(column, row)
        else if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) setGain(column, row, gain(column, row) + 1)
        else if (event.key === Qt.Key_Minus) setGain(column, row, gain(column, row) - 1)
        else if (event.key === Qt.Key_0) setGain(column, row, 0)
        else event.accepted = false
    }

    Repeater { // rows
        model: 8
        Item {
            id: line
            required property int index
            readonly property int first: {
                for (let s = 0; s < 8; ++s) if (root.on(s, index)) return s
                return -1
            }
            y: index * root.rowHeight
            width: root.width
            height: root.rowHeight
            Rectangle { // the bus, drawn from its first plug to its controls
                visible: line.first >= 0
                x: line.first * root.columnStep + root.columnWidth / 2
                width: parent.width - x - 8
                height: 2
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.line
            }
            Rectangle { visible: line.index === 5; width: parent.width; height: 1; color: Theme.line }
        }
    }
    Repeater { // cables
        model: 8
        Rectangle {
            required property int index
            readonly property int last: {
                for (let b = 7; b >= 0; --b) if (root.on(index, b)) return b
                return -1
            }
            visible: last >= 0
            x: index * root.columnStep + root.columnWidth / 2 - 1.5
            width: 3
            height: (last + 0.5) * root.rowHeight
            color: root.stripColours[index]
            opacity: desk.values["strip_" + Theme.strips[index] + "_mute"] ? 0.3 : 1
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
            readonly property bool current: root.activeFocus && root.column === s && root.row === b
            x: s * root.columnStep
            y: b * root.rowHeight
            width: root.columnWidth
            height: root.rowHeight
            Accessible.role: Accessible.CheckBox
            Accessible.name: qsTr("%1 to %2").arg(desk.values["strip_" + Theme.strips[s] + "_label"] || Theme.stripTitles[s]).arg(Theme.buses[b])
            Accessible.checkable: true
            Accessible.checked: plugged
            Accessible.focusable: true
            Accessible.focused: current
            Rectangle {
                anchors.centerIn: parent
                width: 20; height: 20; radius: 10
                color: cell.plugged ? root.stripColours[cell.s] : Theme.well
                border.width: cell.current ? 3 : 2
                border.color: cell.current ? Theme.ink : cell.plugged ? Theme.ground : hover.containsMouse ? Theme.quiet : Theme.line
                Rectangle { visible: cell.plugged; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: Theme.well }
            }
            Rectangle {
                visible: cell.plugged && cell.db !== 0
                x: parent.width / 2 + 11
                anchors.verticalCenter: parent.verticalCenter
                width: amount.implicitWidth + 4; height: 15
                color: Theme.ground
                Text { id: amount; anchors.centerIn: parent; text: Theme.dbText(cell.db); color: Theme.ink; font.pixelSize: Theme.small }
            }
            MouseArea {
                id: hover
                anchors.fill: parent
                hoverEnabled: true
                onClicked: { root.column = cell.s; root.row = cell.b; root.forceActiveFocus(Qt.MouseFocusReason); root.toggle(cell.s, cell.b) }
                onWheel: (wheel) => { if (cell.plugged) root.setGain(cell.s, cell.b, cell.db + (wheel.angleDelta.y > 0 ? 1 : -1)) }
            }
        }
    }
}
