import QtQuick
import QtQuick.Controls.Basic
import "."

// A line in a right-click menu.
MenuItem {
    id: root
    property color dot: "transparent"
    property bool marked: false
    property bool dotted: false     // leaves room for a dot, so that all lines of the menu start together
    height: visible ? 30 : 0
    Accessible.name: text + (marked ? ", " + qsTr("chosen") : "")
    indicator: null
    contentItem: Item {
        Rectangle {
            visible: root.dotted
            width: 9; height: 9; radius: 5
            anchors.verticalCenter: parent.verticalCenter
            color: root.dot
        }
        Text {
            x: root.dotted ? 17 : 0
            width: parent.width - x - 18
            height: parent.height
            text: root.text; textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: Theme.body; verticalAlignment: Text.AlignVCenter
            color: root.enabled ? Theme.ink : Theme.quiet
            opacity: root.enabled ? 1 : 0.6
        }
        Text {
            visible: root.marked
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: "\u2713"; color: Theme.ink; font.pixelSize: Theme.body
        }
    }
    background: Rectangle {
        radius: 5
        color: root.highlighted ? Qt.tint(Theme.panel, Qt.rgba(0.62, 0.75, 0.85, 0.16)) : "transparent"
        Rectangle { x: 1; width: 2; height: 15; anchors.verticalCenter: parent.verticalCenter; radius: 1
            visible: root.highlighted; color: root.dot.a > 0 ? root.dot : Theme.busInk }
    }
}
