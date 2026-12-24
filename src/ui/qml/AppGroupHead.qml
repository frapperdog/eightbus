import QtQuick
import "."

// Names the strip that the apps below it play in.
Item {
    id: root
    required property var panel
    required property var row
    readonly property color colour: panel.placeColour(row.place)
    height: 26
    Rectangle { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: root.colour }
    Text {
        id: title
        x: 26
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: root.panel.placeName(root.row.place) + (root.row.place === "mixed" ? "  " + qsTr("streams in different places") : "")
        color: Theme.ink; font.pixelSize: Theme.small; font.weight: Font.DemiBold
    }
    Rectangle { x: title.x + title.width + 8; width: parent.width - x - 4; height: 1; anchors.verticalCenter: parent.verticalCenter; color: root.colour; opacity: 0.45 }
}
