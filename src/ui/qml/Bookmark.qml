import QtQuick
import QtQuick.Controls.Basic
import "."

// Remembers an assignment. Filled in the strip's colour while it is remembered.
Rectangle {
    id: root
    property bool on: false
    property color tint: Theme.busInk
    property string name: ""
    signal toggled()

    implicitWidth: 26
    implicitHeight: 26
    radius: 4
    color: on ? tint : Theme.well
    border.width: activeFocus ? 2 : 1
    border.color: activeFocus ? Theme.ink : on ? tint : Theme.line
    opacity: enabled ? 1 : 0.45
    activeFocusOnTab: visible && enabled
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.onPressAction: toggled()
    Keys.onSpacePressed: toggled()
    Keys.onReturnPressed: toggled()
    Canvas {
        id: mark
        anchors.centerIn: parent
        width: 11; height: 14
        readonly property color ink: root.on ? Theme.well : mouse.containsMouse ? Theme.ink : Theme.quiet
        onInkChanged: requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.beginPath()
            c.moveTo(1, 1); c.lineTo(10, 1); c.lineTo(10, 12.5); c.lineTo(5.5, 9); c.lineTo(1, 12.5); c.closePath()
            c.lineJoin = "round"; c.lineWidth = 1.5
            c.strokeStyle = ink; c.stroke()
            if (root.on) { c.fillStyle = ink; c.fill() }
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: { root.forceActiveFocus(Qt.MouseFocusReason); root.toggled() }
    }
    ToolTip.visible: mouse.containsMouse
    ToolTip.delay: 500
    ToolTip.text: name
}
