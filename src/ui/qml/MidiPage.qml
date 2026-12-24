import QtQuick
import "."

Item {
    id: root
    readonly property var midi: desk.extras.midi || ({})
    readonly property string learning: midi.learning || ""
    function control(key) { return desk.values["midi_" + key.replace(/\./g, "_")] || "" }
    function words(control) {
        const part = control.split(" ")
        return part[0] === "cc" ? "CC " + part[2] : part[0] === "note" ? qsTr("Note %1").arg(part[2]) : part[0] === "bend" ? qsTr("Bend %1").arg(part[1]) : ""
    }
    Component.onDestruction: if (learning !== "") desk.run("midi.learn", { key: "" })

    component Learn: Key {
        property string target
        property string words
        readonly property string control: root.control(target)
        width: 58; height: 26
        tint: Theme.solo
        accent: control !== ""
        on: root.learning === target
        text: on ? qsTr("Move it") : root.words(control) || qsTr("Learn")
        name: words + (control ? ", " + control : "")
        onToggled: desk.run("midi.learn", { key: on ? "" : target })
        Keys.onDeletePressed: desk.set("midi." + target, "")
    }
    component Heading: Text { height: 20; color: Theme.quiet; font.pixelSize: Theme.small }

    Heading { x: 82; text: qsTr("Level") }
    Heading { x: 144; text: qsTr("Mute") }
    Heading { x: 206; text: qsTr("Solo") }
    Heading { x: 342; text: qsTr("Level") }
    Heading { x: 404; text: qsTr("Mute") }
    Repeater {
        model: Theme.strips
        Row {
            id: row
            required property int index
            required property string modelData
            readonly property string title: desk.values["strip_" + modelData + "_label"] || Theme.stripTitles[index]
            y: 20 + index * 31
            spacing: 4
            Text { width: 78; height: 26; verticalAlignment: Text.AlignVCenter; text: row.title; color: Theme.ink; font.pixelSize: Theme.body; elide: Text.ElideRight }
            Learn { target: "strip." + row.modelData + ".gain"; words: qsTr("%1 level").arg(row.title) }
            Learn { target: "strip." + row.modelData + ".mute"; words: qsTr("Mute %1").arg(row.title) }
            Learn { target: "strip." + row.modelData + ".solo"; words: qsTr("Solo %1").arg(row.title) }
        }
    }
    Repeater {
        model: Theme.buses
        Row {
            id: busRow
            required property int index
            required property string modelData
            x: 300
            y: 20 + index * 31
            spacing: 4
            Text { width: 38; height: 26; verticalAlignment: Text.AlignVCenter; text: busRow.modelData; color: Theme.ink; font.pixelSize: Theme.body }
            Learn { target: "bus." + busRow.modelData + ".gain"; words: qsTr("Bus %1 level").arg(busRow.modelData) }
            Learn { target: "bus." + busRow.modelData + ".mute"; words: qsTr("Mute bus %1").arg(busRow.modelData) }
        }
    }
    Text {
        y: 274
        width: parent.width - 100
        wrapMode: Text.WordWrap
        text: root.learning !== "" ? (root.midi.devices || []).length ? qsTr("Now move a fader or push a button on your controller. Press again to cancel.") : qsTr("No MIDI controller found. Connect one, then move something on it.")
            : (root.midi.devices || []).length ? qsTr("Found: %1").arg(root.midi.devices.join(", ")) : qsTr("Press Learn, then move something on your MIDI controller. Delete forgets a control.")
        color: root.learning !== "" ? Theme.solo : Theme.quiet
        font.pixelSize: Theme.small
        maximumLineCount: 3
        elide: Text.ElideRight
    }
    Key {
        objectName: "midiForget"
        visible: root.learning !== "" && root.control(root.learning) !== ""
        anchors.right: parent.right
        y: 274; width: 80; height: 26
        text: qsTr("Forget it")
        accent: true
        onToggled: { const key = root.learning; desk.run("midi.learn", { key: "" }); desk.set("midi." + key, "") }
    }
}
