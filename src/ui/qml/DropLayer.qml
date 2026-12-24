import QtQuick
import "."

// What an app being dragged shows on top of the window. It only draws: the panel has the mouse.
Item {
    id: root
    required property var panel     // the Apps panel
    required property Item strips   // the area that holds the strips
    required property var shown     // the strips on screen, in order
    required property real step
    visible: panel.dragged !== null

    readonly property point at: panel.dragged ? mapFromItem(panel, panel.dragAt.x, panel.dragAt.y) : Qt.point(-1, -1)
    // The virtual strip under the pointer, or -1.
    readonly property int over: {
        if (!panel.dragged || at.y < strips.y || at.y > strips.y + strips.height || at.x < strips.x) return -1
        const strip = shown[Math.floor((at.x - strips.x) / step)]
        return strip >= 5 ? strip : -1
    }

    Repeater {
        model: root.shown
        Rectangle {
            id: target
            required property int index
            required property int modelData
            readonly property bool open: modelData >= 5
            readonly property bool chosen: root.over === modelData
            readonly property var place: open ? root.panel.places[modelData - 5] : null
            objectName: "drop" + modelData
            x: root.strips.x + index * root.step
            y: root.strips.y
            width: root.step - 6
            height: root.strips.height
            radius: 6
            color: !open ? Qt.alpha(Theme.ground, 0.65) : Qt.alpha(place.colour, chosen ? 0.28 : 0.08)
            border.width: open ? 2 : 0
            border.color: open ? place.colour : "transparent"
            // A soft glow around the strip that the app would go to.
            Repeater {
                model: target.chosen ? 4 : 0
                Rectangle {
                    required property int index
                    anchors { fill: parent; margins: -2 * (index + 1) }
                    radius: 6 + 2 * (index + 1)
                    color: "transparent"
                    border.width: 2
                    border.color: Qt.alpha(target.place.colour, 0.34 - index * 0.08)
                }
            }
            Rectangle {
                visible: target.open
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 66 }
                width: Math.min(tag.implicitWidth + 16, parent.width - 8)
                height: 24; radius: 4
                color: target.chosen ? target.place.colour : Theme.well
                border.color: target.open ? target.place.colour : "transparent"
                Text {
                    id: tag
                    anchors.centerIn: parent
                    text: target.chosen ? qsTr("Drop here") : target.open ? target.place.place.toUpperCase() : ""
                    color: target.chosen ? Theme.well : target.open ? target.place.colour : Theme.ink
                    font.pixelSize: Theme.small; font.weight: Font.Bold
                }
            }
        }
    }
    Rectangle {
        id: card
        objectName: "dragCard"
        readonly property var row: root.panel.dragged || ({ name: "", image: "" })
        width: 176; height: 44; radius: 6
        x: Math.max(4, Math.min(root.width - width - 4, root.at.x + 12))
        y: Math.max(4, Math.min(root.height - height - 4, root.at.y + 10))
        color: "#242931"
        border.color: root.over < 0 ? Theme.line : root.panel.places[root.over - 5].colour
        AppIcon { x: 9; anchors.verticalCenter: parent.verticalCenter; source: card.row.image }
        Column {
            x: 46; width: parent.width - x - 8
            anchors.verticalCenter: parent.verticalCenter
            Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: card.row.name; color: Theme.ink; font.pixelSize: Theme.body; font.weight: Font.DemiBold }
            Text {
                width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText
                text: root.over < 0 ? qsTr("Drop on a strip") : root.panel.places[root.over - 5].text
                color: Theme.quiet; font.pixelSize: Theme.small
            }
        }
    }
}
