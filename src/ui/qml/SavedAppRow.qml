import QtQuick
import "."

// One remembered app. It may not be running.
Item {
    id: root
    required property var panel
    required property var row       // {app, name, image, place, running}
    readonly property color colour: panel.placeColour(row.place)

    height: 44
    TapHandler {
        acceptedButtons: Qt.RightButton
        enabled: !!desk.profilesAvailable
        onTapped: root.panel.editProfile(root.row)
    }
    Rectangle { x: 2; y: 7; width: 4; height: 30; radius: 2; color: root.colour }
    AppIcon { x: 14; anchors.verticalCenter: parent.verticalCenter; source: root.row.image; opacity: root.row.running ? 1 : 0.6 }
    Column {
        x: 50
        width: picker.x - x - 8
        spacing: 1
        anchors.verticalCenter: parent.verticalCenter
        Text { width: parent.width; textFormat: Text.PlainText; elide: Text.ElideRight; text: root.row.name; color: Theme.ink; font.pixelSize: Theme.body; font.weight: Font.DemiBold }
        Text { width: parent.width; elide: Text.ElideRight; text: root.row.running ? qsTr("Changes apply now") : qsTr("Applies at next start"); color: Theme.quiet; font.pixelSize: Theme.small }
    }
    PlacePicker {
        id: picker
        objectName: "savedPlace"
        x: 190; width: 126
        anchors.verticalCenter: parent.verticalCenter
        places: root.panel.places
        place: root.row.place
        name: qsTr("Where %1 plays").arg(root.row.name)
        onChosen: (place) => root.panel.changeSaved(root.row, place)
    }
    Text {
        x: 330
        anchors.verticalCenter: parent.verticalCenter
        text: root.row.running ? qsTr("Playing now") : qsTr("Not running")
        color: root.row.running ? "#56d58a" : Theme.quiet
        font.pixelSize: Theme.small
    }
    Key {
        objectName: "forget"
        x: parent.width - width - 4; width: 62
        anchors.verticalCenter: parent.verticalCenter
        accent: true
        text: qsTr("Forget"); name: qsTr("Forget where %1 plays").arg(root.row.name)
        Accessible.role: Accessible.Button
        onToggled: root.panel.forget(root.row)
    }
}
