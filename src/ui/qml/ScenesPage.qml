import QtQuick
import "."

Item {
    id: root
    readonly property var scenes: desk.extras.scenes || []
    readonly property bool exists: scenes.some(s => s.name === field.typed.trim())
    property string doubted: ""   // the scene whose deletion waits for a second press
    function save() {
        if (field.typed.trim() === "") return
        desk.run("scene.save", { name: field.typed.trim() })
        field.typed = ""
    }

    Entry {
        id: field
        objectName: "sceneName"
        width: parent.width - 92
        maximum: 32
        placeholder: qsTr("Name for the mix as it is now")
        draft: true
        onEntered: root.save()
    }
    Key {
        objectName: "sceneSave"
        anchors.right: parent.right
        width: 84; height: 26
        text: root.exists ? qsTr("Replace") : qsTr("Save")
        name: root.exists ? qsTr("Replace this scene") : qsTr("Save this scene")
        accent: true
        onToggled: root.save()
    }
    Text {
        y: 34
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("A scene keeps every level, route and sound setting. Loading one leaves your devices and strip names alone.")
        color: Theme.quiet
        font.pixelSize: Theme.small
    }
    Text { visible: root.scenes.length === 0; y: 84; text: qsTr("No scenes yet."); color: Theme.ink; font.pixelSize: Theme.body }
    ScrollList {
        y: 72
        width: parent.width
        height: parent.height - y
        Repeater {
            model: root.scenes
            Item {
                id: row
                required property var modelData
                width: parent.width
                height: 34
                Text { width: parent.width - 250; anchors.verticalCenter: parent.verticalCenter; text: row.modelData.name; color: Theme.ink; font.pixelSize: Theme.body; elide: Text.ElideRight }
                Row {
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    spacing: 6
                    Key { width: 64; text: qsTr("Load"); name: qsTr("Load %1").arg(row.modelData.name); accent: true; onToggled: desk.run("scene.load", { name: row.modelData.name }) }
                    Key { width: 64; text: qsTr("Hotkey"); name: qsTr("Global hotkey for %1").arg(row.modelData.name); tint: Theme.busInk; on: row.modelData.hotkey
                        onToggled: desk.set("hotkey.scene." + row.modelData.name, !on) }
                    Key {
                        width: 96
                        on: root.doubted === row.modelData.name
                        text: on ? qsTr("Really delete?") : qsTr("Delete")
                        name: qsTr("Delete %1").arg(row.modelData.name)
                        onToggled: {
                            if (!on) { root.doubted = row.modelData.name; return }
                            root.doubted = ""
                            desk.run("scene.delete", { name: row.modelData.name })
                        }
                        onActiveFocusChanged: if (!activeFocus && on) root.doubted = ""
                    }
                }
            }
        }
    }
}
