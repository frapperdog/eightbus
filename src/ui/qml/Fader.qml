import QtQuick
import "."

// Drag, scroll or use the keyboard: arrows 1 dB, Shift+arrows 0.1 dB, Page Up/Down 6 dB, 0 or double-click for 0 dB.
FocusScope {
    id: root
    property real value: 0
    property bool horizontal: false
    property color tint: Theme.busInk
    property string name: ""
    signal moved(real db)
    signal sideways(int step)

    readonly property real handle: 14
    readonly property real travel: (horizontal ? width : height) - handle
    function change(db) { root.moved(Math.round(Math.max(-60, Math.min(12, db)) * 10) / 10) }

    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: name + ", " + Theme.dbText(value) + (value > -60 ? " decibels" : "")
    Accessible.focusable: true

    Keys.onPressed: (event) => {
        const fine = event.modifiers & Qt.ShiftModifier ? 0.1 : 1
        event.accepted = true
        if (event.key === Qt.Key_Up) change(value + fine)
        else if (event.key === Qt.Key_Down) change(value - fine)
        else if (event.key === Qt.Key_Right) horizontal ? change(value + fine) : sideways(1)
        else if (event.key === Qt.Key_Left) horizontal ? change(value - fine) : sideways(-1)
        else if (event.key === Qt.Key_PageUp) change(value + 6)
        else if (event.key === Qt.Key_PageDown) change(value - 6)
        else if (event.key === Qt.Key_0 || event.key === Qt.Key_Home) change(0)
        else if (event.key === Qt.Key_End) change(-60)
        else event.accepted = false
    }

    Rectangle { // track
        color: Theme.well
        radius: 2
        x: root.horizontal ? 0 : (root.width - width) / 2
        y: root.horizontal ? (root.height - height) / 2 : 0
        width: root.horizontal ? root.width : 4
        height: root.horizontal ? 4 : root.height
    }
    Rectangle { // 0 dB mark
        color: Theme.quiet
        readonly property real at: Theme.toPosition(0) * root.travel + root.handle / 2
        x: root.horizontal ? at : (root.width - width) / 2
        y: root.horizontal ? (root.height - height) / 2 : root.height - at
        width: root.horizontal ? 1 : 16
        height: root.horizontal ? 14 : 1
    }
    Rectangle {
        id: knob
        readonly property real at: Theme.toPosition(root.value) * root.travel
        x: root.horizontal ? at : (root.width - width) / 2
        y: root.horizontal ? (root.height - height) / 2 : root.travel - at
        width: root.horizontal ? root.handle : 28
        height: root.horizontal ? 20 : root.handle
        radius: 3
        color: Theme.busInk
        border.width: root.activeFocus ? 2 : 0
        border.color: Theme.solo
        Rectangle {
            anchors.centerIn: parent
            width: root.horizontal ? 2 : parent.width - 8
            height: root.horizontal ? parent.height - 6 : 2
            color: root.horizontal ? Theme.ground : Qt.darker(root.tint, 1.7)
        }
    }
    MouseArea {
        anchors.fill: parent
        property real grab: 0
        function position(mouse) { return root.horizontal ? mouse.x : root.height - mouse.y }
        onPressed: (mouse) => {
            root.forceActiveFocus(Qt.MouseFocusReason)
            // Taking hold of the knob must not make it jump.
            const offset = position(mouse) - (knob.at + root.handle / 2)
            grab = Math.abs(offset) <= root.handle ? offset : 0
            if (grab === 0 && offset !== 0) positionChanged(mouse)
        }
        onPositionChanged: (mouse) => root.change(Theme.toDb((position(mouse) - grab - root.handle / 2) / root.travel))
        onDoubleClicked: root.change(0)
        onWheel: (wheel) => root.change(root.value + (wheel.angleDelta.y > 0 ? 1 : -1))
    }
}
