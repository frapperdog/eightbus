import QtQuick
import "."

Item {
    id: root
    readonly property var hotkeys: desk.extras.hotkeys || ({})
    function title(strip) { return desk.values["strip_" + Theme.strips[strip] + "_label"] || Theme.stripTitles[strip] }
    // What the desktop says each key is, in one line.
    readonly property string chosen: {
        const all = hotkeys.keys || {}
        return Object.keys(all).map(id => describe(id) + ": " + (all[id] || qsTr("no key"))).join("   ")
    }
    function describe(id) {
        const part = id.split(".")
        if (part[0] === "scene") return id.slice(6)
        if (part[0] === "bus") return qsTr("Mute %1").arg(part[1])
        const strip = title(Theme.strips.indexOf(part[1]))
        return part[2] === "route" ? strip + " \u2192 " + part[3] : (part[2] === "mute" ? qsTr("Mute %1") : qsTr("Solo %1")).arg(strip)
    }

    component Pick: Key {
        property string target
        property string words
        width: 32; height: 24
        tint: Theme.busInk
        on: desk.values["hotkey_" + target.replace(/\./g, "_")] === true
        name: qsTr("Hotkey for %1").arg(words)
        onToggled: desk.set("hotkey." + target, !on)
    }

    Text { width: parent.width; text: qsTr("Pick what should have a hotkey. Your desktop then asks which keys to use, and they work in every app."); wrapMode: Text.WordWrap; color: Theme.quiet; font.pixelSize: Theme.small }
    Repeater {
        model: 8
        Row {
            id: row
            required property int index
            readonly property string key: "strip." + Theme.strips[index]
            y: 34 + index * 27
            spacing: 4
            Text { width: 84; height: 24; verticalAlignment: Text.AlignVCenter; text: root.title(row.index); color: Theme.ink; font.pixelSize: Theme.body; elide: Text.ElideRight }
            Pick { width: 44; text: qsTr("Mute"); target: row.key + ".mute"; words: qsTr("Mute %1").arg(root.title(row.index)) }
            Pick { width: 44; text: qsTr("Solo"); target: row.key + ".solo"; words: qsTr("Solo %1").arg(root.title(row.index)) }
            Repeater {
                model: Theme.buses
                Pick { required property string modelData; text: modelData; target: row.key + ".route." + modelData + ".on"; words: qsTr("%1 to %2").arg(root.title(row.index)).arg(modelData) }
            }
        }
    }
    Row {
        y: 34 + 8 * 27
        spacing: 4
        Text { width: 180; height: 24; verticalAlignment: Text.AlignVCenter; text: qsTr("Mute bus"); color: Theme.ink; font.pixelSize: Theme.body }
        Repeater { model: Theme.buses; Pick { required property string modelData; text: modelData; target: "bus." + modelData + ".mute"; words: qsTr("Mute bus %1").arg(modelData) } }
    }
    Text {
        y: 284
        width: parent.width - 116
        height: 44
        wrapMode: Text.WordWrap
        elide: Text.ElideRight
        text: ({ off: qsTr("For a scene, use the Hotkey button in the list of scenes."), waiting: qsTr("Waiting for the desktop."), asking: qsTr("Asking the desktop."),
                 refused: qsTr("The desktop did not assign any keys. Choose them in its settings."),
                 unsupported: qsTr("This desktop does not offer global hotkeys. Bind a command such as \u201ceightbusctl toggle strip.in1.mute\u201d in its own settings.") })[root.hotkeys.state] || root.chosen
        color: root.hotkeys.state === "unsupported" || root.hotkeys.state === "refused" ? Theme.solo : Theme.quiet
        font.pixelSize: Theme.small
    }
    Key {
        visible: root.hotkeys.state === "ready" || root.hotkeys.state === "refused"
        anchors.right: parent.right
        y: 284; width: 104; height: 26
        text: qsTr("Change keys")
        name: qsTr("Change keys in the desktop\u2019s settings")
        accent: true
        onToggled: desk.run("hotkeys.configure", {})
    }
}
