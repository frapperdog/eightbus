import QtQuick
import QtQuick.Controls.Basic
import "."

Popup {
    id: editor
    objectName: "appProfile"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 402; height: 354; padding: 20
    modal: true; focus: true
    property string keyName: ""
    property string original: ""
    property string picture: ""
    property bool saveVolume: false
    property bool saveMute: false
    property real level: 100
    property bool muted: false
    property int request: 0
    property string error: ""
    readonly property string iconName: iconField.typed.trim()
    readonly property string preview: iconName ? desk.themeIcon(iconName) : picture
    closePolicy: request ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 9 }
    function edit(row) {
        const a = desk.apps.find(s => s.app === row.app) || desk.savedApps.find(s => s.app === row.app)
        if (!a) return
        const p = a.profile || {}
        keyName = row.app
        original = a.originalName || a.name
        picture = a.originalImage || ""
        nameField.typed = p.label || ""
        iconField.typed = p.icon || ""
        saveVolume = p.volume !== undefined
        saveMute = p.mute !== undefined
        level = Math.min(100, row.volume ?? p.volume ?? 100)
        muted = row.mute ?? p.mute ?? false
        request = 0
        error = ""
        open()
    }
    function save() {
        const p = {}
        if (nameField.typed.trim()) p.label = nameField.typed.trim()
        if (iconName) p.icon = iconName
        if (saveVolume) p.volume = level
        if (saveMute) p.mute = muted
        request = desk.run("app.profile", {app: keyName, profile: p})
    }
    Connections {
        target: desk
        function onAppReply(id, reason, skipped, total) {
            if (!editor.request || id !== editor.request) return
            editor.request = 0
            if (reason) editor.error = qsTr("Could not save. Check the state folder.")
            else editor.close()
        }
        function onRunningChanged() { if (!desk.running) { editor.request = 0; editor.close() } }
    }
    contentItem: Item {
        AppIcon { width: 36; height: 36; source: editor.preview }
        Text { x: 49; text: qsTr("App preferences"); font.bold: true; font.pixelSize: 16; color: Theme.ink }
        Text { x: 49; y: 21; width: 310; text: editor.keyName; textFormat: Text.PlainText; elide: Text.ElideRight; font.pixelSize: 11; color: Theme.quiet }
        component LabelText: Text { font.pixelSize: 12; color: Theme.ink; height: 28; verticalAlignment: Text.AlignVCenter }
        LabelText { y: 54; text: qsTr("Display name") }
        Entry { id: nameField; objectName: "profileName"; x: 114; y: 54; width: 248; maximum: 48; draft: true; placeholder: editor.original; name: qsTr("Display name") }
        LabelText { y: 91; text: qsTr("Theme icon") }
        Entry { id: iconField; objectName: "profileIcon"; x: 114; y: 91; width: 248; maximum: 96; draft: true; placeholder: qsTr("Automatic"); name: qsTr("Theme icon name") }
        Text { x: 114; y: 121; font.pixelSize: 11; color: editor.iconName && !editor.preview ? Theme.solo : Theme.quiet
            text: editor.iconName && !editor.preview ? qsTr("Icon not found in this theme") : qsTr("Try audio-headphones or firefox") }
        Rectangle { y: 148; height: 1; width: parent.width; color: Theme.line; opacity: 0.6 }
        LabelText { y: 158; text: qsTr("Remember volume") }
        LabelText { y: 193; text: qsTr("Remember mute") }
        component SwitchKey: Key {
            x: 303; width: 59; text: on ? qsTr("On") : qsTr("Off"); tint: "#52ddc5"
        }
        SwitchKey { y: 161; objectName: "saveVolume"; name: qsTr("Remember volume"); on: editor.saveVolume; onToggled: editor.saveVolume = !editor.saveVolume }
        SwitchKey { y: 196; objectName: "saveMute"; name: qsTr("Remember mute"); on: editor.saveMute; onToggled: editor.saveMute = !editor.saveMute }
        LabelText { y: 158; anchors.right: parent.right; anchors.rightMargin: 74; color: Theme.quiet; text: Math.round(editor.level) + "%" }
        LabelText { y: 193; anchors.right: parent.right; anchors.rightMargin: 74; color: Theme.quiet; text: editor.muted ? qsTr("Muted") : qsTr("Unmuted") }
        Text { y: 232; width: parent.width; wrapMode: Text.WordWrap; font.pixelSize: 12; lineHeight: 1.15
            color: editor.error ? Theme.alarm : Theme.quiet
            text: editor.error || qsTr("New streams start at the levels you remember. Adjust the app row to change them. Individual streams stay independent.") }
        Key { y: 286; text: qsTr("Reset"); enabled: !editor.request
            onToggled: { nameField.typed = ""; iconField.typed = ""; editor.saveVolume = false; editor.saveMute = false; editor.error = "" } }
        Row {
            anchors.right: parent.right; y: 286; spacing: 7
            Key { text: qsTr("Cancel"); enabled: !editor.request; onToggled: editor.close() }
            Key { objectName: "saveProfile"; text: qsTr("Save"); width: 70; enabled: !editor.request && (!editor.iconName || editor.preview !== "")
                opacity: enabled ? 1 : 0.45; on: true; tint: "#52ddc5"; onToggled: editor.save() }
        }
    }
}
