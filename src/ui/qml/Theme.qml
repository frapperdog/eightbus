pragma Singleton
import QtQuick

// Each strip owns one patch-cable colour. It marks the fader and every bus the strip feeds.
QtObject {
    readonly property color ground: "#101114"
    readonly property color panel: "#1a1c21"
    readonly property color well: "#0b0d10"
    readonly property color line: "#596271"
    readonly property color ink: "#e6e8ec"
    readonly property color quiet: "#a6afbd"
    readonly property color alarm: "#f05252"
    readonly property color solo: "#f5c451"
    readonly property color busInk: "#d4dae4"
    readonly property var cables: ["#f0a93b", "#ee8055", "#e8739a", "#c48bec", "#929ff5", "#5cbcf0", "#48cbb0", "#a8cf5c"]

    readonly property var strips: ["in1", "in2", "in3", "in4", "in5", "v1", "v2", "v3"]
    readonly property var stripTitles: ["Input 1", "Input 2", "Input 3", "Input 4", "Input 5", "Virtual 1", "Virtual 2", "Virtual 3"]
    readonly property var buses: ["A1", "A2", "A3", "A4", "A5", "B1", "B2", "B3"]

    readonly property var channels: ["FL", "FR", "FC", "LFE", "RL", "RR", "SL", "SR"]

    readonly property var channelCounts: [1, 2, 3, 4, 5, 6, 7, 8].map(n => ({ name: String(n), description: n === 1 ? qsTr("Mono") : n === 2 ? qsTr("Stereo") : qsTr("%1 channels").arg(n) }))

    property real wheelStep: 1
    property real fineStep: 0.1
    property int holdFrames: 30
    property int clipFrames: 0
    readonly property string mono: "monospace"
    readonly property int small: 11
    readonly property int body: 13
    readonly property int title: 17

    // Fader and meter share this scale, so a level lines up with the fader mark beside it.
    // The upper half covers the levels people actually work at.
    function toPosition(db) { return db <= -60 ? 0 : Math.pow(Math.min(1, (db + 60) / 72), 1.6) }
    function toDb(position) { return Math.max(-60, Math.min(12, -60 + 72 * Math.pow(Math.max(0, position), 1 / 1.6))) }
    function clock(seconds) { const s = Math.floor(seconds || 0); return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0") }
    function dbText(db) { return db <= -60 ? "Off" : (db > 0 ? "+" : db < 0 ? "\u2212" : "") + Math.abs(db).toFixed(1) }
}
