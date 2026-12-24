import QtQuick
import "."

// Six EQ bands on a curve. Drag a point for frequency and gain, scroll on it for width.
// By keyboard: 1 to 6 pick a band, arrows move it, and the rows below set exact values.
Item {
    id: root
    property var prefixes: []          // the first is shown, all are changed
    property int band: 0
    readonly property string prefix: prefixes[0]
    readonly property string bandKey: prefix + (band + 1) + "."
    readonly property var types: [
        { name: "peak", description: qsTr("Peak") }, { name: "low-shelf", description: qsTr("Low shelf") },
        { name: "high-shelf", description: qsTr("High shelf") }, { name: "low-pass", description: qsTr("Low pass") },
        { name: "high-pass", description: qsTr("High pass") }, { name: "band-pass", description: qsTr("Band pass") },
        { name: "notch", description: qsTr("Notch") }]

    function value(n, name) { return desk.values[(prefix + (n + 1) + "." + name).replace(/\./g, "_")] }
    function put(n, name, v) { for (const p of prefixes) desk.set(p + (n + 1) + "." + name, v) }
    function usesGain(n) { return ["peak", "low-shelf", "high-shelf"].includes(value(n, "type")) }
    function others(name) { return prefixes.slice(1).map(p => p + (band + 1) + "." + name) }

    FocusScope {
        id: graph
        objectName: "eqGraph"
        width: parent.width
        height: parent.height - 3 * 26 - 36
        activeFocusOnTab: true
        readonly property real highest: 18
        readonly property real lowest: -36
        function xOf(freq) { return Math.log(freq / 20) / Math.log(1000) * width }
        function yOf(db) { return (highest - db) / (highest - lowest) * height }
        function freqAt(x) { return Math.round(Math.max(20, Math.min(20000, 20 * Math.pow(1000, x / width)))) }
        function gainAt(y) { return Math.round(Math.max(lowest, Math.min(highest, highest - y / height * (highest - lowest))) * 10) / 10 }
        function move(n, freq, gain) {
            root.put(n, "freq", Math.max(20, Math.min(20000, Math.round(freq))))
            if (root.usesGain(n)) root.put(n, "gain", Math.max(lowest, Math.min(highest, Math.round(gain * 10) / 10)))
        }
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("EQ curve, band %1").arg(root.band + 1)
        Accessible.focusable: true
        Keys.onPressed: (event) => {
            const f = root.value(root.band, "freq"), g = root.value(root.band, "gain")
            const step = event.modifiers & Qt.ShiftModifier ? 0.1 : 1
            event.accepted = true
            if (event.key >= Qt.Key_1 && event.key <= Qt.Key_6) root.band = event.key - Qt.Key_1
            else if (event.key === Qt.Key_Right) move(root.band, Math.max(f + 1, f * Math.pow(2, step / 12)), g)
            else if (event.key === Qt.Key_Left) move(root.band, Math.min(f - 1, f / Math.pow(2, step / 12)), g)
            else if (event.key === Qt.Key_Up) move(root.band, f, g + step)
            else if (event.key === Qt.Key_Down) move(root.band, f, g - step)
            else event.accepted = false
        }
        Rectangle { anchors.fill: parent; color: Theme.well; radius: 4 }
        Repeater {
            model: [100, 1000, 10000]
            Rectangle {
                required property int modelData
                x: graph.xOf(modelData); width: 1; height: graph.height
                color: Theme.panel
                Text { x: 3; anchors.bottom: parent.bottom; anchors.bottomMargin: 2; text: parent.modelData < 1000 ? "100 Hz" : parent.modelData / 1000 + " kHz"; color: Theme.quiet; font.pixelSize: Theme.small }
            }
        }
        Rectangle { y: graph.yOf(0); width: parent.width; height: 1; color: Theme.line }
        Text { x: 4; y: graph.yOf(0) - 15; text: "0 dB"; color: Theme.quiet; font.pixelSize: Theme.small }
        Canvas {
            id: canvas
            anchors.fill: parent
            // Reading every band's values makes this follow all of them.
            readonly property var curve: {
                for (let n = 0; n < 6; ++n) for (const name of ["on", "type", "freq", "gain", "q"]) root.value(n, name)
                return desk.eqCurve(root.prefix, 160)
            }
            onCurveChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                c.beginPath()
                for (let i = 0; i < curve.length; ++i) c.lineTo(i / (curve.length - 1) * width, Math.max(-4, Math.min(height + 4, graph.yOf(curve[i]))))
                c.strokeStyle = Theme.ink
                c.lineWidth = 2
                c.stroke()
            }
        }
        Repeater {
            model: 6
            Rectangle {
                id: point
                required property int index
                readonly property bool current: root.band === index
                width: 20; height: 20; radius: 10
                x: graph.xOf(root.value(index, "freq") || 20) - 10
                y: graph.yOf(root.usesGain(index) ? root.value(index, "gain") : 0) - 10
                z: current ? 1 : 0
                color: current ? Theme.solo : Theme.line
                opacity: root.value(index, "on") ? 1 : 0.5
                Text { anchors.centerIn: parent; text: point.index + 1; color: point.current ? Theme.well : Theme.ink; font.pixelSize: Theme.small; font.weight: Font.Bold }
                MouseArea {
                    anchors.fill: parent
                    preventStealing: true
                    onPressed: { root.band = point.index; graph.forceActiveFocus(Qt.MouseFocusReason) }
                    onPositionChanged: (mouse) => {
                        const p = mapToItem(graph, mouse.x, mouse.y)
                        graph.move(point.index, graph.freqAt(p.x), graph.gainAt(p.y))
                    }
                    onDoubleClicked: root.put(point.index, "gain", 0)
                    onWheel: (wheel) => root.put(point.index, "q", Number(Math.max(0.3, Math.min(100, root.value(point.index, "q") * (wheel.angleDelta.y > 0 ? 1.12 : 1 / 1.12))).toFixed(2)))
                }
            }
        }
        Rectangle { anchors.fill: parent; color: "transparent"; radius: 4; border.width: graph.activeFocus ? 2 : 0; border.color: Theme.ink }
    }
    Row {
        y: graph.height + 6
        spacing: 4
        Repeater {
            model: 6
            Key {
                required property int index
                width: 30
                text: index + 1
                name: qsTr("Edit band %1").arg(index + 1)
                accent: root.value(index, "on") === true
                tint: Theme.solo
                on: root.band === index
                onToggled: root.band = index
            }
        }
    }
    Key {
        x: 220; y: graph.height + 6
        width: 76
        text: root.value(root.band, "on") ? qsTr("Band is on") : qsTr("Band is off")
        name: qsTr("Band %1").arg(root.band + 1)
        tint: Theme.busInk
        on: root.value(root.band, "on") === true
        onToggled: root.put(root.band, "on", !on)
    }
    DevicePicker {
        plain: true
        anchors.right: parent.right
        y: graph.height + 5
        width: 130
        name: qsTr("Shape of band %1").arg(root.band + 1)
        choices: root.types
        device: root.value(root.band, "type") || ""
        onChosen: (type) => root.put(root.band, "type", type)
    }
    Column {
        y: graph.height + 34
        width: parent.width
        SettingRow { width: parent.width; label: qsTr("Frequency"); unit: " Hz"; spread: "octaves"; key: root.bandKey + "freq"; alsoSet: root.others("freq") }
        SettingRow { width: parent.width; label: qsTr("Gain"); unit: " dB"; step: 1; decimals: 1; key: root.bandKey + "gain"; alsoSet: root.others("gain"); enabled: root.usesGain(root.band); opacity: enabled ? 1 : 0.4 }
        SettingRow { width: parent.width; label: qsTr("Narrowness"); spread: "octaves"; decimals: 2; key: root.bandKey + "q"; alsoSet: root.others("q"); describe: (v) => "Q " + v.toFixed(2) }
    }
}
