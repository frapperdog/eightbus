import QtQuick
import QtQuick.Controls.Basic
import "."

ComboBox {
    id: root
    property string device: ""     // the chosen node name, empty for none
    property var choices: []
    property string name: ""
    // A plain list of words: no empty entry and no second line.
    property bool plain: false
    signal chosen(string node)

    readonly property var options: {
        if (plain) return choices
        const list = [{ name: "", description: qsTr("No device") }]
        for (const d of choices) list.push(d)
        // Keep an unplugged device in the list, so it stays chosen and can return.
        if (device !== "" && !choices.some(d => d.name === device)) list.push({ name: device, description: qsTr("Unplugged"), gone: true })
        return list
    }
    model: options
    // Set by hand, because choosing an entry or a new device list would break a binding.
    function show() { currentIndex = Math.max(0, options.findIndex(d => d.name === device)) }
    onOptionsChanged: Qt.callLater(show)
    Component.onCompleted: show()
    onActivated: (index) => root.chosen(options[index].name)
    readonly property var current: options.find(d => d.name === device) || options[0]
    Accessible.name: name + ", " + current.description
    font.pixelSize: Theme.small
    implicitHeight: 26

    hoverEnabled: !plain
    // Always show device names as plain text, including long PipeWire node IDs.
    component DeviceTip: ToolTip {
        objectName: "deviceTip"
        required property var deviceInfo
        delay: 450
        margins: 8
        padding: 9
        width: Math.min(420, details.implicitWidth + 18)
        contentItem: Text {
            id: details
            textFormat: Text.PlainText
            text: parentTip.deviceInfo.description + "\n" + parentTip.deviceInfo.name
            wrapMode: Text.WrapAnywhere
            color: Theme.ink
            font.pixelSize: Theme.small
        }
        background: Rectangle { color: Theme.well; border.color: Theme.line; radius: 5 }
        id: parentTip
    }
    DeviceTip {
        deviceInfo: root.current
        visible: root.hovered && !root.plain && root.device !== "" && !root.popup.visible
    }

    contentItem: Text {
        textFormat: Text.PlainText
        leftPadding: 7
        rightPadding: 16
        text: root.current.description
        color: root.device === "" ? Theme.quiet : root.current.gone ? Theme.alarm : Theme.ink
        font: root.font
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    indicator: Text {
        x: root.width - width - 6
        anchors.verticalCenter: parent.verticalCenter
        text: "\u25be"
        color: Theme.quiet
        font.pixelSize: Theme.small
    }
    background: Rectangle {
        radius: 4
        color: Theme.well
        border.width: root.activeFocus ? 2 : 1
        border.color: root.activeFocus ? Theme.ink : Theme.line
    }
    delegate: ItemDelegate {
        id: item
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : 0
        height: modelData.name === "" || root.plain ? 28 : 42
        highlighted: root.highlightedIndex === index
        hoverEnabled: !root.plain
        DeviceTip {
            deviceInfo: item.modelData
            visible: root.popup.visible && item.hovered && !root.plain && item.modelData.name !== ""
        }
        contentItem: Column {
            spacing: 1
            Text { textFormat: Text.PlainText; width: parent.width; text: item.modelData.description; color: Theme.ink; font.pixelSize: Theme.body; elide: Text.ElideRight }
            // Several devices can share a description. The node name tells them apart.
            Text { textFormat: Text.PlainText; visible: item.modelData.name !== "" && !root.plain; width: parent.width; text: item.modelData.name; color: Theme.quiet; font.pixelSize: Theme.small; elide: Text.ElideMiddle }
        }
        background: Rectangle { color: item.highlighted ? Theme.line : "transparent" }
    }
    popup: Popup {
        y: root.height + 2
        width: Math.max(root.width, root.plain ? 130 : 330)
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 300)
        padding: 4
        margins: 8
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            ScrollBar.vertical: ScrollBar {}
        }
        background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 4 }
    }
}
