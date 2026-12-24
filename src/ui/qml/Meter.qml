import QtQuick
import "."

// Fixed sample-peak colours, independent of the user's strip palette.
// Each channel has three solid bands. Shared gaps cut them into LEDs.
Item {
    id: root
    property int channels: 2
    property bool horizontal: false
    property var level: (channel) => -100
    property var ghost: null
    property int frame: 0
    property bool online: true
    property real peak: -100
    property bool clipped: false
    property int lastClip: 0
    readonly property color green: "#56d58a"
    readonly property color amber: "#ffc457"
    readonly property color red: "#ff595e"
    readonly property real span: horizontal ? width : height
    readonly property int count: Math.max(4, Math.round(span / 5))
    readonly property int warn: Math.floor(Theme.toPosition(-6) * count)
    readonly property int limit: Math.floor(Theme.toPosition(0) * count)

    function reset() {
        clipped = false
        peak = -100
        for (let c = 0; c < bars.count; ++c) bars.itemAt(c).held = -100
    }
    onFrameChanged: {
        if (!online) { reset(); return }
        let highest = -100, hottest = -100
        for (let c = 0; c < bars.count; ++c) {
            const bar = bars.itemAt(c)
            bar.db = level(c)
            hottest = Math.max(hottest, bar.db)
            bar.before = ghost ? ghost(c) : -100
            // Use the existing meter cadence instead of a timer per channel.
            if (bar.db >= bar.held || frame - bar.since >= Theme.holdFrames) {
                bar.held = bar.db
                bar.since = frame
            }
            highest = Math.max(highest, bar.held)
        }
        peak = highest
        if (hottest >= 0) {
            lastClip = frame
            clipped = true
        } else if (Theme.clipFrames && frame - lastClip >= Theme.clipFrames) clipped = false
    }
    onOnlineChanged: if (!online) reset()

    function steps(db) {
        if (db <= -60) return 0
        // Never light an amber or red LED early due to rounding.
        const n = Math.floor(Theme.toPosition(db) * count) + 1
        return db < -6 ? Math.min(warn, n) : db < 0 ? Math.min(limit, n) : Math.min(count, n)
    }
    function edge(n) { return Math.round(span * n / count) }

    Repeater {
        id: bars
        model: root.channels
        Item {
            id: bar
            required property int index
            property real db: -100
            property real before: -100
            property real held: -100
            property int since: 0
            readonly property real thick: ((root.horizontal ? root.height : root.width) - root.channels + 1) / root.channels
            x: root.horizontal ? 0 : index * (thick + 1)
            y: root.horizontal ? index * (thick + 1) : 0
            width: root.horizontal ? root.width : thick
            height: root.horizontal ? thick : root.height
            Repeater {
                model: 3
                Rectangle {
                    required property int index
                    readonly property real start: root.edge([0, root.warn, root.limit][index])
                    readonly property real end: root.edge([root.warn, root.limit, root.count][index])
                    x: root.horizontal ? start : 0
                    y: root.horizontal ? 0 : root.span - end
                    width: root.horizontal ? end - start : bar.width
                    height: root.horizontal ? bar.height : end - start
                    color: [root.green, root.amber, root.red][index]
                }
            }
            // Dim the pre-fader signal and leave the rest of the scale barely lit.
            Repeater {
                model: 2
                Rectangle {
                    required property int index
                    readonly property real at: root.online ? root.edge(root.steps(index === 0 ? bar.db : Math.max(bar.before, bar.db))) : 0
                    x: root.horizontal ? at : 0
                    width: root.horizontal ? root.span - at : bar.width
                    height: root.horizontal ? bar.height : root.span - at
                    color: Theme.well
                    opacity: 0.72
                }
            }
            Rectangle {
                visible: bar.held > -60 && bar.held > bar.db
                readonly property real at: root.edge(root.steps(bar.held))
                x: root.horizontal ? at - 3 : 0
                y: root.horizontal ? 0 : root.span - at + 1
                width: root.horizontal ? 2 : bar.width
                height: root.horizontal ? bar.height : 2
                color: bar.held >= 0 ? root.red : bar.held >= -6 ? root.amber : Theme.ink
            }
        }
    }
    Repeater {
        model: root.count - 1
        Rectangle {
            required property int index
            readonly property int at: root.edge(index + 1)
            x: root.horizontal ? at : 0
            y: root.horizontal ? 0 : root.height - at
            width: root.horizontal ? 1 : root.width
            height: root.horizontal ? root.height : 1
            color: Theme.well
        }
    }
}
