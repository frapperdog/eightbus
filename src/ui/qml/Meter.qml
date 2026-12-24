import QtQuick
import "."

// One bar per channel. The dim part is the level before the fader.
Item {
    id: root
    property int channels: 2
    property bool horizontal: false
    property color tint: Theme.busInk
    property var level: (channel) => -100
    property var ghost: null

    Repeater {
        model: root.channels
        Rectangle {
            id: bar
            required property int index
            readonly property real thick: ((root.horizontal ? root.height : root.width) - (root.channels - 1)) / root.channels
            readonly property real db: root.level(index)
            x: root.horizontal ? 0 : index * (thick + 1)
            y: root.horizontal ? index * (thick + 1) : 0
            width: root.horizontal ? root.width : thick
            height: root.horizontal ? thick : root.height
            color: Theme.well
            Rectangle {
                visible: root.ghost !== null
                readonly property real at: root.ghost ? Theme.toPosition(root.ghost(bar.index)) : 0
                anchors.bottom: parent.bottom
                width: root.horizontal ? parent.width * at : parent.width
                height: root.horizontal ? parent.height : parent.height * at
                color: root.tint
                opacity: 0.28
            }
            Rectangle {
                readonly property real at: Theme.toPosition(bar.db)
                anchors.bottom: parent.bottom
                width: root.horizontal ? parent.width * at : parent.width
                height: root.horizontal ? parent.height : parent.height * at
                // Above 0 dB the device will clip.
                color: bar.db > 0 ? Theme.alarm : root.tint
            }
        }
    }
}
