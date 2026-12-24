import QtQuick
import "."

// A latching button. Its word stays readable in both states, so colour is never the only sign.
Rectangle {
    id: root
    property bool on: false
    property bool lightBar: false
    property string text: ""
    property string name: text
    property color tint: Theme.alarm
    property bool accent: false  // brighter text while not latched
    property int textSize: Theme.small
    signal toggled()

    implicitWidth: label.implicitWidth + 16
    implicitHeight: lightBar ? 26 : 24
    radius: 4
    color: lightBar ? "#242931" : on ? tint : Theme.well
    border.width: activeFocus ? 2 : 1
    border.color: activeFocus ? Theme.ink : lightBar ? (mouse.containsMouse ? Theme.quiet : "#49525f") : on ? tint : Theme.line
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.onPressAction: toggled()
    Keys.onSpacePressed: toggled()
    Keys.onReturnPressed: toggled()
    Rectangle {
        visible: root.lightBar
        anchors.fill: parent
        anchors.margins: root.border.width
        radius: 3
        gradient: Gradient {
            GradientStop { position: 0; color: mouse.pressed ? "#1b2027" : "#444d5a" }
            GradientStop { position: 0.2; color: mouse.pressed ? "#232932" : "#313843" }
            GradientStop { position: 1; color: mouse.pressed ? "#313843" : "#1b2027" }
        }
    }
    Rectangle {
        visible: root.lightBar
        anchors.horizontalCenter: parent.horizontalCenter
        y: 4; width: 23; height: 3; radius: 1
        color: root.on ? root.tint : "#101318"
    }
    Text {
        id: label
        anchors.verticalCenterOffset: root.lightBar ? 3 : 0
        anchors.centerIn: parent
        width: Math.min(implicitWidth, root.width - 6)
        elide: Text.ElideRight
        text: root.text
        textFormat: Text.PlainText
        color: root.lightBar ? (root.on ? Qt.lighter(root.tint, 1.2) : "#c1c9d3")
                             : root.on ? Theme.well : root.accent ? Theme.ink : Theme.quiet
        font.pixelSize: root.textSize
        font.weight: root.on ? Font.Bold : Font.Medium
    }
    MouseArea {
        id: mouse
        hoverEnabled: root.lightBar
        anchors.fill: parent
        onClicked: { root.forceActiveFocus(Qt.MouseFocusReason); root.toggled() }
    }
}
