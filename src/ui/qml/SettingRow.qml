import QtQuick
import "."

// One setting: name, slider, value. Arrows step, Shift steps finely, 0 or double-click returns to the default.
FocusScope {
    id: root
    property string key: ""            // for example strip.in1.gate.attack
    property var alsoSet: []           // further keys that follow this one
    property string label: ""
    property string unit: ""
    property string spread: "even"      // "even", "octaves" (frequencies, Q) or "time" (finer near zero)
    property real step: 1
    property int decimals: step < 1 ? 1 : 0
    property int labelWidth: 86
    property int valueWidth: 64
    property var describe: null        // turns the value into words, or returns "" to show the number
    property string name: label

    readonly property var range: desk.limits(key)
    readonly property real value: { const v = desk.values[key.replace(/\./g, "_")]; return v === undefined ? 0 : v }
    readonly property string valueText: (describe && describe(value)) || (value < 0 ? "\u2212" : "") + Math.abs(value).toFixed(decimals) + unit

    function toPosition(v) {
        if (spread === "octaves") return Math.log(v / range.min) / Math.log(range.max / range.min)
        const p = (v - range.min) / (range.max - range.min)
        return spread === "time" ? Math.pow(p, 1 / 3) : p
    }
    function fromPosition(p) {
        p = Math.max(0, Math.min(1, p))
        if (spread === "octaves") return range.min * Math.pow(range.max / range.min, p)
        return range.min + (range.max - range.min) * (spread === "time" ? p * p * p : p)
    }
    function change(v) {
        const unitSize = Math.pow(10, -decimals)
        v = Math.max(range.min, Math.min(range.max, Math.round(v / unitSize) * unitSize))
        v = Number(v.toFixed(decimals))
        desk.set(key, v)
        for (const other of alsoSet) desk.set(other, v)
    }
    function nudge(direction, fine) {
        const least = direction * Math.pow(10, -decimals)
        if (spread === "even") return change(value + direction * step * (fine ? 0.1 : 1))
        const next = spread === "octaves" ? value * Math.pow(2, direction / (fine ? 48 : 12)) : fromPosition(toPosition(value) + direction * (fine ? 0.004 : 0.02))
        change(Math.abs(next - value) < Math.abs(least) ? value + least : next)
    }

    implicitHeight: 26
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: name + ", " + valueText
    Accessible.focusable: true
    Keys.onPressed: (event) => {
        const fine = event.modifiers & Qt.ShiftModifier
        event.accepted = true
        if (event.key === Qt.Key_Right || event.key === Qt.Key_Up) nudge(1, fine)
        else if (event.key === Qt.Key_Left || event.key === Qt.Key_Down) nudge(-1, fine)
        else if (event.key === Qt.Key_PageUp) change(fromPosition(toPosition(value) + 0.1))
        else if (event.key === Qt.Key_PageDown) change(fromPosition(toPosition(value) - 0.1))
        else if (event.key === Qt.Key_Home) change(range.min)
        else if (event.key === Qt.Key_End) change(range.max)
        else if (event.key === Qt.Key_0) change(range.def)
        else event.accepted = false
    }

    Text {
        width: root.labelWidth - 6
        anchors.verticalCenter: parent.verticalCenter
        text: root.label
        color: Theme.ink
        font.pixelSize: Theme.body
        elide: Text.ElideRight
    }
    Item {
        id: track
        x: root.labelWidth
        width: root.width - root.labelWidth - root.valueWidth
        height: root.height
        readonly property real travel: width - 12
        Rectangle { width: parent.width; height: 4; radius: 2; anchors.verticalCenter: parent.verticalCenter; color: Theme.well }
        Rectangle { // where the default is
            x: 6 + track.travel * root.toPosition(root.range.def ?? 0)
            width: 1; height: 12
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.quiet
        }
        Rectangle {
            x: track.travel * root.toPosition(root.value)
            width: 12; height: 18; radius: 3
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.busInk
            border.width: root.activeFocus ? 2 : 0
            border.color: Theme.solo
        }
        MouseArea {
            anchors.fill: parent
            preventStealing: true
            onPressed: (mouse) => {
                root.forceActiveFocus(Qt.MouseFocusReason)
                if (Math.abs(mouse.x - 6 - track.travel * root.toPosition(root.value)) > 8) positionChanged(mouse)
            }
            onPositionChanged: (mouse) => root.change(root.fromPosition((mouse.x - 6) / track.travel))
            onDoubleClicked: root.change(root.range.def)
            onWheel: (wheel) => root.nudge(wheel.angleDelta.y > 0 ? 1 : -1, false)
        }
    }
    Text {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: root.valueText
        width: root.valueWidth - 4
        horizontalAlignment: Text.AlignRight
        elide: Text.ElideRight
        font.family: Theme.mono
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 10
        color: Theme.ink
        font.pixelSize: Theme.body
    }
}
