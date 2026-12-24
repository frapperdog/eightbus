import QtQuick
import QtQuick.Controls.Basic
import "."

// One app in the Apps panel, or one of its streams.
Item {
    id: root
    required property var panel
    required property var row       // see AppPanel.describe()
    readonly property bool stream: row.kind === "stream"
    readonly property color colour: panel.placeColour(row.place)

    readonly property bool showPeak: desk.preferences?.appPeaks === 1 && !!desk.profilesAvailable
    readonly property bool pending: row.streams.some(s => s.route === "moving")
    readonly property bool failed: row.streams.some(s => s.route === "unconfirmed")
    height: stream ? 38 : 44
    opacity: panel.dragged && panel.dragged.app === row.app && (panel.dragged.stream < 0 || panel.dragged.stream === row.stream) ? 0.4 : 1
    Keys.onMenuPressed: panel.openMenu(row, picker, picker.width / 2, picker.height)

    Rectangle { visible: root.stream; anchors.fill: parent; anchors.leftMargin: 12; color: Theme.well; opacity: 0.45; radius: 4 }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (point) => root.panel.openMenu(root.row, root, point.position.x, point.position.y)
    }
    Rectangle { x: 2; y: 7; width: 4; height: parent.height - 14; radius: 2; color: root.colour }

    Item {
        id: arrow
        visible: !root.stream && root.row.count > 1
        x: 8; width: 18; height: 26
        anchors.verticalCenter: parent.verticalCenter
        activeFocusOnTab: visible
        Accessible.role: Accessible.Button
        Accessible.name: root.row.open ? qsTr("Hide the streams of %1").arg(root.row.name) : qsTr("Show the streams of %1").arg(root.row.name)
        Accessible.onPressAction: root.panel.toggleOpen(root.row.app)
        Keys.onSpacePressed: root.panel.toggleOpen(root.row.app)
        Keys.onReturnPressed: root.panel.toggleOpen(root.row.app)
        Rectangle { anchors.fill: parent; radius: 3; color: "transparent"; border.width: arrow.activeFocus ? 2 : 0; border.color: Theme.ink }
        Text {
            anchors.centerIn: parent
            text: "\u25b8"; rotation: root.row.open ? 90 : 0
            color: arrowMouse.containsMouse ? Theme.ink : Theme.quiet
            font.pixelSize: Theme.title
        }
        MouseArea { id: arrowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: root.panel.toggleOpen(root.row.app) }
    }
    AppIcon {
        visible: !root.stream
        x: 28
        anchors.verticalCenter: parent.verticalCenter
        source: root.row.image
    }
    Column {
        x: root.stream ? 50 : 64
        width: picker.x - x - 8
        spacing: 1
        anchors.verticalCenter: parent.verticalCenter
        Text {
            width: parent.width; textFormat: Text.PlainText; elide: Text.ElideRight
            text: root.row.name; color: Theme.ink
            font.pixelSize: root.stream ? Theme.small + 1 : Theme.body
            font.weight: root.stream ? Font.Normal : Font.DemiBold
        }
        Text {
            width: parent.width; textFormat: Text.PlainText; elide: Text.ElideRight
            text: root.row.note; color: root.failed ? Theme.solo : root.pending ? root.colour : Theme.quiet; font.pixelSize: Theme.small
        }
    }
    MouseArea {
        id: grip
        objectName: "grip"
        x: 28; width: picker.x - x - 4; height: parent.height
        enabled: root.row.movable
        hoverEnabled: true
        preventStealing: true
        cursorShape: pressed && root.panel.dragged ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        property point start
        property bool begun: false      // Escape ends a drag while the button is still down
        ToolTip.visible: containsMouse && !pressed && nameTip !== ""
        ToolTip.delay: 600
        ToolTip.text: nameTip
        readonly property string nameTip: root.row.media ? root.row.name === root.row.media ? root.row.media : root.row.name + "\n" + root.row.media : root.row.name
        onPressed: (mouse) => { start = Qt.point(mouse.x, mouse.y); begun = false }
        onPositionChanged: (mouse) => {
            if (!pressed) return
            if (begun ? !root.panel.dragged : Math.hypot(mouse.x - start.x, mouse.y - start.y) <= 6) return
            begun = true
            root.panel.drag(root.row, grip, mouse.x, mouse.y)
        }
        onReleased: root.panel.drop()
        onCanceled: root.panel.cancelDrag()
    }
    PlacePicker {
        id: picker
        objectName: "place"
        x: 170; width: 112
        anchors.verticalCenter: parent.verticalCenter
        enabled: root.row.movable
        opacity: enabled ? 1 : 0.55
        places: root.panel.places
        place: root.row.place
        name: qsTr("Where %1 plays").arg(root.row.name)
        onChosen: (place) => root.panel.send(root.row, place)
    }
    Bookmark {
        objectName: "remember"
        visible: !root.stream
        x: 288
        anchors.verticalCenter: parent.verticalCenter
        on: root.row.saved
        tint: root.colour
        enabled: root.row.saved || (root.row.place !== "mixed" && root.row.app !== "")
        name: root.row.saved ? qsTr("Remembered. Forget where %1 plays").arg(root.row.name)
            : enabled ? qsTr("Remember where %1 plays").arg(root.row.name)
            : qsTr("Send all of %1 to one place to remember it").arg(root.row.name)
        onToggled: root.panel.remember(root.row)
    }
    Key {
        objectName: "mute"
        x: 320; width: 42
        anchors.verticalCenter: parent.verticalCenter
        lightBar: true
        text: qsTr("Mute"); name: qsTr("Mute %1").arg(root.row.name)
        on: root.row.mute
        onToggled: root.panel.mute(root.row, !root.row.mute)
    }
    Item {
        visible: root.showPeak
        x: volume.x + 7; y: parent.height - 8; height: 4; width: volume.width - 14
        readonly property real db: visible ? Math.max(-100, ...root.row.streams.map(s => desk.appPeak(s.serial, desk.meterTick))) : -100
        Rectangle { anchors.fill: parent; color: Theme.well; radius: 2 }
        Rectangle {
            width: parent.width * Math.min(1, Math.max(0, (parent.db + 60) / 60))
            height: parent.height; radius: 2
            color: parent.db >= 0 ? "#ff595e" : parent.db >= -6 ? "#ffc457" : "#56d58a"
        }
    }
    Slider {
        id: volume
        anchors.verticalCenterOffset: root.showPeak ? -3 : 0
        objectName: "appVolume"
        x: 366
        width: percent.x - x - 2
        anchors.verticalCenter: parent.verticalCenter
        from: 0; to: 100; stepSize: 1
        Accessible.name: qsTr("%1 volume").arg(root.row.name)
        // The volumes of all its streams when the drag began. They keep their proportions.
        property var held: null
        onPressedChanged: held = pressed ? root.panel.volumesOf(root.row) : null
        onMoved: { settling.restart(); root.panel.setVolume(held || root.panel.volumesOf(root.row), value, root.row) }
        // Follow the app, except while it is being dragged and until the mixer has caught up.
        Timer { id: settling; interval: 300 }
        Binding { target: volume; property: "value"; value: Math.min(100, root.row.volume); when: !volume.pressed && !settling.running; restoreMode: Binding.RestoreNone }
        background: Rectangle { x: 7; y: volume.height / 2 - 2; width: volume.width - 14; height: 4; radius: 2; color: Theme.well }
        handle: Rectangle {
            x: volume.visualPosition * (volume.width - width)
            y: (volume.height - height) / 2
            width: 12; height: 20; radius: 3
            color: Theme.busInk
            border.width: volume.activeFocus ? 2 : 0
            border.color: Theme.solo
        }
    }
    Text {
        id: percent
        x: parent.width - width - 2
        width: 32
        horizontalAlignment: Text.AlignRight
        anchors.verticalCenter: parent.verticalCenter
        text: Math.round(root.row.volume) + "%"
        font.family: Theme.mono
        color: Theme.ink
        font.pixelSize: Theme.small
    }
}
