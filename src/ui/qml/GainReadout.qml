import QtQuick
import QtQuick.Controls.Basic as Controls
import "."

// Keep live updates separate from the draft. Only Enter writes to the mixer.
Rectangle {
    id: root
    required property Fader fader
    readonly property bool compact: fader.horizontal
    property bool editing: false
    width: compact ? 44 : 78
    height: 19
    radius: 3
    color: editing || mouse.containsMouse ? Theme.well : "transparent"
    border.width: editing ? 1 : 0
    border.color: input.valid ? Theme.ink : Theme.alarm

    function begin() {
        input.text = fader.value.toFixed(1)
        editing = true
        input.forceActiveFocus(Qt.OtherFocusReason)
        input.selectAll()
    }
    function closeEditor() {
        editing = false
        fader.forceActiveFocus(Qt.OtherFocusReason)
    }
    Connections {
        target: root.fader
        function onEditRequested() { root.begin() }
    }
    Text {
        anchors.fill: parent
        visible: !root.editing
        horizontalAlignment: root.compact ? Text.AlignRight : Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: Theme.dbText(root.fader.value) + (!root.compact && root.fader.value > -60 ? " dB" : "")
        color: Theme.ink
        font.family: Theme.mono
        font.pixelSize: 12
    }
    MouseArea {
        id: mouse
        visible: !root.editing
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.IBeamCursor
        onDoubleClicked: root.begin()
    }
    TextInput {
        id: input
        objectName: "gainDraft"
        visible: root.editing
        anchors.fill: parent
        anchors.leftMargin: 2; anchors.rightMargin: 2
        horizontalAlignment: TextInput.AlignHCenter
        verticalAlignment: TextInput.AlignVCenter
        selectByMouse: true
        selectionColor: Theme.busInk
        selectedTextColor: Theme.well
        clip: true
        activeFocusOnTab: false
        color: Theme.ink
        font.family: Theme.mono
        font.pixelSize: 12
        Accessible.name: qsTr("%1 in decibels").arg(root.fader.name)
        readonly property string normalized: text.trim().replace(",", ".").replace("−", "-")
        readonly property real db: Number(normalized)
        readonly property bool valid: /^[+-]?(?:[0-9]{1,2}(?:\.[0-9]?)?|\.[0-9])$/.test(normalized) && db >= -60 && db <= 12
        onAccepted: {
            if (!valid) { selectAll(); return }
            root.fader.change(db)
            root.closeEditor()
        }
        Keys.onEscapePressed: root.closeEditor()
        onActiveFocusChanged: if (!activeFocus) root.editing = false
    }
    Controls.ToolTip {
        visible: root.editing || mouse.containsMouse
        delay: root.editing ? 0 : 550
        margins: 8
        padding: 8
        contentItem: Text {
            text: !root.editing ? qsTr("Double-click the number or press F2 on the fader")
                : !input.valid ? qsTr("Enter −60 to +12 dB, up to one decimal place")
                : qsTr("Enter to apply · Esc to cancel · −60 dB is off")
            color: Theme.ink
            font.pixelSize: Theme.small
        }
        background: Rectangle { color: Theme.well; border.color: Theme.line; radius: 5 }
    }
}
