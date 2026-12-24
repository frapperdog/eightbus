import QtQuick
import "."

// A line to type in. Enter or leaving it hands over the text, Escape puts the old one back.
Rectangle {
    id: root
    property string value: ""
    property string placeholder: ""
    property string name: placeholder
    property int maximum: 256
    property bool draft: false    // stays as typed until Enter
    property alias typed: input.text
    signal entered(string text)

    implicitHeight: 26
    radius: 4
    color: Theme.well
    border.width: input.activeFocus ? 2 : 1
    border.color: input.activeFocus ? Theme.ink : Theme.line
    TextInput {
        id: input
        objectName: "input"
        anchors { fill: parent; leftMargin: 7; rightMargin: 7 }
        verticalAlignment: TextInput.AlignVCenter
        text: root.value
        color: Theme.ink
        font.pixelSize: Theme.small
        clip: true
        maximumLength: root.maximum
        selectByMouse: true
        activeFocusOnTab: true
        Accessible.name: root.name
        function done() {
            const given = text.trim()
            if (given !== root.value) root.entered(given)
            text = Qt.binding(() => root.value)
        }
        onActiveFocusChanged: if (activeFocus) selectAll(); else if (!root.draft) done()
        Keys.onReturnPressed: { if (root.draft) root.entered(text.trim()); else done(); selectAll() }
        Keys.onEscapePressed: (event) => { event.accepted = text !== root.value; text = Qt.binding(() => root.value) }
    }
    Text {
        visible: input.text === ""
        anchors { fill: parent; leftMargin: 7 }
        verticalAlignment: Text.AlignVCenter
        text: root.placeholder
        color: Theme.quiet
        font.pixelSize: Theme.small
        elide: Text.ElideRight
    }
}
