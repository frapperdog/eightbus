import QtQuick
import QtQuick.Controls.Basic
import "."

// Chooses where an app plays: a virtual strip, or the desktop's default output.
ComboBox {
    id: root
    required property var places    // {place, text, colour} for each choice
    property string place: ""       // one of them, or "mixed"
    property string name: ""
    signal chosen(string place)

    readonly property var current: places.find(p => p.place === place) || { text: qsTr("Mixed"), colour: Theme.quiet }
    model: places
    textRole: "text"
    function show() { currentIndex = places.findIndex(p => p.place === place) }
    onPlaceChanged: show()
    onPlacesChanged: Qt.callLater(show)
    Component.onCompleted: show()
    onActivated: (index) => { const next = places[index].place; Qt.callLater(show); root.chosen(next) }
    Accessible.name: name + ", " + current.text
    font.pixelSize: Theme.small
    implicitWidth: 112
    implicitHeight: 26

    component Dot: Rectangle { width: 8; height: 8; radius: 4 }
    contentItem: Item {
        Dot { x: 7; anchors.verticalCenter: parent.verticalCenter; color: root.current.colour }
        Text {
            x: 21
            width: parent.width - x - 17
            height: parent.height
            textFormat: Text.PlainText
            text: root.current.text
            color: Theme.ink
            font: root.font
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
    }
    indicator: Text {
        x: root.width - width - 6
        anchors.verticalCenter: parent.verticalCenter
        text: "\u25be"
        color: Theme.quiet
        font.pixelSize: Theme.small
    }
    background: Rectangle {
        radius: 5
        color: root.hovered || root.popup.visible ? Qt.tint(Theme.well, Qt.alpha(root.current.colour, 0.14)) : Theme.well
        border.width: root.activeFocus ? 2 : 1
        border.color: root.activeFocus ? Theme.ink : Theme.line
    }
    delegate: ItemDelegate {
        id: item
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : 0
        height: 28
        highlighted: root.highlightedIndex === index
        Accessible.name: modelData.text
        contentItem: Item {
            Dot { anchors.verticalCenter: parent.verticalCenter; color: item.modelData.colour }
            Text {
                x: 16; width: parent.width - 30; height: parent.height
                textFormat: Text.PlainText; text: item.modelData.text
                color: Theme.ink; font.pixelSize: Theme.body; elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
            Text {
                visible: item.modelData.place === root.place
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "\u2713"; color: Theme.ink; font.pixelSize: Theme.body
            }
        }
        background: Rectangle {
            color: item.highlighted ? Qt.alpha(item.modelData.colour, 0.20)
                 : item.modelData.place === root.place ? Qt.alpha(item.modelData.colour, 0.09) : "transparent"
            radius: 5
        }
    }
    popup: Popup {
        y: root.height + 2
        width: 190
        implicitHeight: contentItem.implicitHeight + 8
        padding: 4
        margins: 8
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
        }
        background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 7 }
    }
}
