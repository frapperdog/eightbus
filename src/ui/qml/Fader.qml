import QtQuick
import "."

// Drag, scroll or use the keyboard: arrows 1 dB, Shift+arrows fine adjustment, Page Up/Down 6 dB, 0 or double-click for 0 dB.
FocusScope {
    id: root
    property real value: 0
    property bool horizontal: false
    property color tint: Theme.busInk
    property string name: ""
    signal moved(real db)
    signal editRequested()
    signal sideways(int step)

    readonly property real handle: 14
    readonly property real travel: (horizontal ? width : height) - handle
    function change(db) { root.moved(Math.round(Math.max(-60, Math.min(12, db)) * 10) / 10) }

    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: name + ", " + Theme.dbText(value) + (value > -60 ? " decibels" : "")
    Accessible.focusable: true

    Keys.onPressed: (event) => {
        const fine = event.modifiers & Qt.ShiftModifier ? Theme.fineStep : 1
        event.accepted = true
        if (event.key === Qt.Key_Up) change(value + fine)
        else if (event.key === Qt.Key_Down) change(value - fine)
        else if (event.key === Qt.Key_Right) horizontal ? change(value + fine) : sideways(1)
        else if (event.key === Qt.Key_Left) horizontal ? change(value - fine) : sideways(-1)
        else if (event.key === Qt.Key_PageUp) change(value + 6)
        else if (event.key === Qt.Key_PageDown) change(value - 6)
        else if (event.key === Qt.Key_0 || event.key === Qt.Key_Home) change(0)
        else if (event.key === Qt.Key_F2) editRequested()
        else if (event.key === Qt.Key_End) change(-60)
        else event.accepted = false
    }

    // Use the same 7 px inset as the meters, independent of the cap size.
    Rectangle {
        anchors.centerIn: parent
        width: root.horizontal ? root.width : 7
        height: root.horizontal ? 7 : root.height
        radius: 3.5
        color: "#373c45"
        Rectangle {
            anchors.fill: parent
            anchors.bottomMargin: 1
            radius: 3
            color: "#07090c"
        }
    }
    Repeater {
        model: root.horizontal ? [0] : [12, 6, 0, -6, -12, -18, -24, -36, -48, -60]
        Item {
            id: tick
            required property int modelData
            readonly property real at: Math.round(Theme.toPosition(modelData) * root.travel + root.handle / 2)
            readonly property int length: modelData === 0 ? (root.horizontal ? 4 : 12) : modelData % 12 === 0 ? 7 : 4
            x: root.horizontal ? at : Math.round(root.width / 2)
            y: root.horizontal ? Math.round(root.height / 2) : Math.round(root.height) - at
            Rectangle {
                x: root.horizontal ? 0 : -5 - tick.length
                y: root.horizontal ? -5 - tick.length : 0
                width: root.horizontal ? 1 : tick.length
                height: root.horizontal ? tick.length : 1
                color: tick.modelData === 0 ? Theme.ink : "#5b6775"
            }
            Rectangle {
                x: root.horizontal ? 0 : 5
                y: root.horizontal ? 5 : 0
                width: root.horizontal ? 1 : tick.length
                height: root.horizontal ? tick.length : 1
                color: tick.modelData === 0 ? Theme.ink : "#5b6775"
            }
        }
    }
    Item {
        id: knob
        readonly property real at: Theme.toPosition(root.value) * root.travel
        readonly property real center: Math.round(at + root.handle / 2)
        x: root.horizontal ? center - width / 2 : (root.width - width) / 2
        y: root.horizontal ? (root.height - height) / 2 : Math.round(root.height) - center - height / 2
        width: root.horizontal ? 18 : 30
        height: root.horizontal ? 18 : 24
        Rectangle {
            anchors.fill: parent
            anchors.margins: root.horizontal ? -1 : -2
            radius: 5
            color: "#66000000"
        }
        Rectangle {
            anchors.fill: parent
            radius: 4
            border.width: root.activeFocus ? 2 : 1
            border.color: root.activeFocus ? Theme.solo : "#657181"
            gradient: Gradient {
                GradientStop { position: 0; color: "#505b69" }
                GradientStop { position: 0.23; color: "#343c48" }
                GradientStop { position: 0.65; color: "#272d36" }
                GradientStop { position: 1; color: "#131820" }
            }
        }
        Rectangle {
            anchors.centerIn: parent
            width: root.horizontal ? 7 : parent.width - 6
            height: root.horizontal ? parent.height - 6 : 7
            radius: 2
            color: "#11151a"
            Rectangle {
                anchors.centerIn: parent
                width: root.horizontal ? 3 : parent.width - 2
                height: root.horizontal ? parent.height - 2 : 3
                radius: 1
                color: Qt.lighter(root.tint, 1.23)
            }
        }
    }
    MouseArea {
        anchors.fill: parent
        // Include the cap overhang at both ends of the scale.
        anchors.leftMargin: root.horizontal ? -2 : 0
        anchors.rightMargin: anchors.leftMargin
        anchors.topMargin: root.horizontal ? 0 : -5
        anchors.bottomMargin: anchors.topMargin
        property real grab: 0
        function position(mouse) { return root.horizontal ? mouse.x + x : root.height - (mouse.y + y) }
        onPressed: (mouse) => {
            root.forceActiveFocus(Qt.MouseFocusReason)
            // Taking hold of the knob must not make it jump.
            const offset = position(mouse) - (knob.at + root.handle / 2)
            grab = Math.abs(offset) <= (root.horizontal ? knob.width : knob.height) / 2 ? offset : 0
            if (grab === 0 && offset !== 0) positionChanged(mouse)
        }
        onPositionChanged: (mouse) => root.change(Theme.toDb((position(mouse) - grab - root.handle / 2) / root.travel))
        onDoubleClicked: root.change(0)
        onWheel: (wheel) => {
            const step = wheel.modifiers & Qt.ShiftModifier ? Theme.fineStep : Theme.wheelStep
            if (wheel.angleDelta.y) root.change(root.value + Math.sign(wheel.angleDelta.y) * step)
        }
    }
}
