import QtQuick
import "."

// A latching button. Its word stays readable in both states, so colour is never the only sign.
Rectangle {
    id: root
    property bool on: false
    property string text: ""
    property string name: text
    property color tint: Theme.alarm
    property bool accent: false  // brighter text while not latched
    property int textSize: Theme.small
    signal toggled()

    implicitWidth: label.implicitWidth + 16
    implicitHeight: 24
    radius: 4
    color: on ? tint : Theme.well
    border.width: activeFocus ? 2 : 1
    border.color: activeFocus ? Theme.ink : on ? tint : Theme.line
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.onPressAction: toggled()
    Keys.onSpacePressed: toggled()
    Keys.onReturnPressed: toggled()
    Text {
        id: label
        anchors.centerIn: parent
        width: Math.min(implicitWidth, root.width - 6)
        elide: Text.ElideRight
        text: root.text
        color: root.on ? Theme.well : root.accent ? Theme.ink : Theme.quiet
        font.pixelSize: root.textSize
        font.weight: root.on ? Font.Bold : Font.Medium
    }
    MouseArea {
        anchors.fill: parent
        onClicked: { root.forceActiveFocus(Qt.MouseFocusReason); root.toggled() }
    }
}
