import QtQuick
import "."

// The app's own icon. A plain outline takes its place only when this computer has none for it.
Item {
    id: root
    property string source: ""
    implicitWidth: 28
    implicitHeight: 28
    Image {
        id: picture
        anchors.fill: parent
        source: root.source
        sourceSize: Qt.size(64, 64)
        fillMode: Image.PreserveAspectFit
        mipmap: true
    }
    Rectangle {
        visible: picture.status !== Image.Ready
        anchors { fill: parent; margins: 3 }
        radius: 4
        color: "transparent"
        border.color: Theme.line
        border.width: 1.5
        Rectangle { x: 1.5; y: 5; width: parent.width - 3; height: 1.5; color: Theme.line }
    }
}
