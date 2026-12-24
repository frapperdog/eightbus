import QtQuick
import QtQuick.Dialogs
import "."

FocusScope {
    id: root
    signal closed()
    Keys.onEscapePressed: closed()

    function pair(a, b) { return [a, a, a, a, a, b, b, b] }
    readonly property var presets: [
        ["#8494a7", "#8494a7", "#8494a7", "#8494a7", "#8494a7", "#50bfae", "#e09a5f", "#9a9ff0"],
        pair("#8494a7", "#50bfae"), pair("#82b1d6", "#82b1d6"),
        pair("#c3b399", "#d88b60"), pair("#626d7c", "#626d7c"), Theme.cables
    ]
    function read(slotName) {
        const list = desk.barColours(slotName)
        return list.length === 8 && Array.from(list).every(c => /^#[0-9a-f]{6}$/i.test(c))
            ? Array.from(list) : presets[0]
    }
    property var current: read("active")
    property var custom: read("custom")
    function apply(list) {
        current = list.slice()
        desk.saveBarColours("active", current)
    }
    function change(index, hex) {
        if (!/^#?[0-9a-f]{6}$/i.test(hex)) return
        const next = current.slice()
        next[index] = "#" + hex.slice(-6).toLowerCase()
        custom = next
        desk.saveBarColours("custom", next)
        apply(next)
    }

    ColorDialog {
        id: picker
        property int stripIndex: 0
        title: qsTr("Choose a strip colour")
        onAccepted: root.change(stripIndex, selectedColor.toString())
    }
    Rectangle { anchors.fill: parent; radius: 6; color: Theme.panel }
    Text {
        x: 14; y: 14; text: qsTr("Strip colours")
        color: Theme.ink; font.pixelSize: Theme.body; font.weight: Font.DemiBold
    }
    Key {
        x: parent.width - width - 14; y: 10
        text: qsTr("Close"); onToggled: root.closed()
    }
    Row {
        x: 14; y: 46; spacing: 6
        Repeater {
            model: [qsTr("Default"), qsTr("Teal"), qsTr("Ice blue"), qsTr("Sand + copper"), qsTr("Graphite"), qsTr("Rainbow"), qsTr("Custom")]
            Key {
                required property int index
                required property string modelData
                text: modelData
                tint: Theme.busInk
                readonly property var paletteValues: index === 6 ? root.custom : root.presets[index]
                readonly property int match: root.presets.findIndex(p => p.join() === root.current.join())
                on: index === (match < 0 ? 6 : match)
                onToggled: root.apply(paletteValues)
            }
        }
    }
    Text {
        x: 14; y: 84; color: Theme.quiet; font.pixelSize: Theme.small
        text: qsTr("Choose a swatch or enter a hex value. Changes save automatically.")
    }
    Column {
        x: 14; y: 108; spacing: 5
        Repeater {
            model: Theme.strips
            Item {
                id: row
                required property int index
                required property string modelData
                readonly property string label: desk.values["strip_" + modelData + "_label"] || Theme.stripTitles[index]
                width: root.width - 28; height: 26
                Text {
                    width: 175; anchors.verticalCenter: parent.verticalCenter
                    color: Theme.ink; font.pixelSize: Theme.body; elide: Text.ElideRight
                    text: row.label
                }
                Rectangle {
                    id: swatch
                    x: 184; width: 100; height: 26; radius: 4
                    color: root.current[row.index]
                    border.color: activeFocus ? Theme.ink : Theme.line
                    border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Choose colour for %1").arg(row.label)
                    function choose() {
                        picker.stripIndex = row.index
                        picker.selectedColor = color
                        picker.open()
                    }
                    Accessible.onPressAction: choose()
                    Keys.onSpacePressed: choose()
                    Keys.onReturnPressed: choose()
                    MouseArea { anchors.fill: parent; onClicked: swatch.choose() }
                }
                Entry {
                    x: 294; width: 102; maximum: 7
                    name: qsTr("%1 hex colour").arg(row.label)
                    value: root.current[row.index]
                    onEntered: (text) => root.change(row.index, text)
                }
                Key {
                    x: 406; width: 66; y: 1
                    text: qsTr("Reset")
                    name: qsTr("Restore default colour for %1").arg(row.label)
                    onToggled: root.change(row.index, root.presets[0][row.index])
                }
            }
        }
    }
}
