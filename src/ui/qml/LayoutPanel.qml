import QtQuick
import "."

FocusScope {
    id: root
    signal closed()
    Keys.onEscapePressed: closed()
    readonly property var all: [0,1,2,3,4,5,6,7]
    readonly property var saved: desk.loadLayout()
    function restore(list) {
        const ids = Array.from(list || [])
        const valid = all.filter(i => ids.includes(i))
        return valid.length ? valid : all.slice()
    }
    property var strips: restore(saved.strips)
    property var buses: restore(saved.buses)
    property var names: all.map(i => typeof saved.names?.[i] === "string" ? saved.names[i].slice(0, 24) : "")
    property bool apps: saved.apps !== false
    property int normalWidth: saved.width > 0 ? saved.width : 1280
    property int normalHeight: saved.height > 0 ? saved.height : 720
    readonly property int hidden: 16 - strips.length - buses.length
    function save() {
        desk.saveLayout({strips, buses, names, apps, width:normalWidth, height:normalHeight})
    }
    function toggle(isStrip, i) {
        const list = isStrip ? strips : buses
        if (list.length === 1 && list.includes(i)) return
        const next = all.filter(n => n === i ? !list.includes(n) : list.includes(n))
        if (isStrip) strips = next
        else buses = next
        save()
    }
    function showAll() {
        strips = all.slice()
        buses = all.slice()
        save()
    }
    function rename(i, text) {
        const copy = names.slice()
        copy[i] = text.trim().slice(0, 24)
        names = copy
        save()
    }
    function toggleApps() { apps = !apps; save() }

    Rectangle { anchors.fill: parent; radius: 6; color: Theme.panel }
    Text { x:14; y:14; text:qsTr("Mixer layout"); color:Theme.ink; font.pixelSize:Theme.body; font.bold:true }
    Key { x:320; y:10; width:94; text:qsTr("Show all"); onToggled:root.showAll() }
    Key { x:422; y:10; width:64; text:qsTr("Close"); onToggled:root.closed() }
    Text { x:14; y:44; text:qsTr("Hidden channels keep mixing. Keep at least one strip and one bus visible."); color:Theme.quiet; font.pixelSize:Theme.small }
    Text { x:14; y:72; text:qsTr("Input strips"); color:Theme.ink; font.pixelSize:Theme.body; font.bold:true }
    Text { x:226; y:72; text:qsTr("Buses"); color:Theme.ink; font.pixelSize:Theme.body; font.bold:true }
    Text { x:330; y:72; text:qsTr("Display name"); color:Theme.ink; font.pixelSize:Theme.body; font.bold:true }
    component VisibilityKey: Key {
        required property bool isStrip
        required property int channel
        readonly property var list: isStrip ? root.strips : root.buses
        width: 58; y: 1
        tint: Theme.busInk
        on: list.includes(channel)
        enabled: !on || list.length > 1
        opacity: enabled ? 1 : 0.55
        text: on ? qsTr("Shown") : qsTr("Hidden")
        name: qsTr("Show %1").arg(isStrip ? Theme.stripTitles[channel] : Theme.buses[channel])
        objectName: (isStrip ? "showStrip" : "showBus") + channel
        onToggled: root.toggle(isStrip, channel)
    }
    Repeater {
        model: 8
        Item {
            id: row
            required property int index
            x:14; y:96 + index * 33; width:472; height:26
            VisibilityKey { isStrip:true; channel:row.index }
            Text {
                x:68; width:128; anchors.verticalCenter:parent.verticalCenter
                text:desk.values["strip_" + Theme.strips[row.index] + "_label"] || Theme.stripTitles[row.index]
                textFormat:Text.PlainText; elide:Text.ElideRight; color:Theme.ink; font.pixelSize:Theme.body
            }
            VisibilityKey { x:212; isStrip:false; channel:row.index }
            Text { x:280; anchors.verticalCenter:parent.verticalCenter; text:Theme.buses[row.index]; color:Theme.ink; font.pixelSize:Theme.body }
            Entry {
                x:316; width:156; maximum:24
                objectName:"busLabel" + row.index
                name:qsTr("Display name for %1").arg(Theme.buses[row.index])
                placeholder:row.index < 5 ? qsTr("Device name") : "Eightbus " + Theme.buses[row.index]
                value:root.names[row.index]
                onEntered:(text) => root.rename(row.index, text)
            }
        }
    }
}
