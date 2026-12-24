import QtQuick
import "."

Item {
    id: root
    property bool receiving: false
    readonly property var streams: (desk.extras.net || {})[receiving ? "in" : "out"] || []
    function words(state) {
        return ({ waiting: qsTr("Waiting"), playing: qsTr("Playing"), sending: qsTr("Sending"), no_address: qsTr("No address"), wrong_kind: qsTr("Unknown format"),
                  wrong_rate: qsTr("Wrong rate"), port_taken: qsTr("Port in use"), unreachable: qsTr("No route") })[state] || ""
    }
    readonly property var formats: [{ name: "16-bit", description: qsTr("16-bit") }, { name: "24-bit", description: qsTr("24-bit") }]

    Row {
        spacing: 4
        Key { objectName: "netSend"; text: qsTr("Send"); name: qsTr("Show streams to send"); tint: Theme.solo; on: !root.receiving; onToggled: root.receiving = false }
        Key { objectName: "netReceive"; text: qsTr("Receive"); name: qsTr("Show streams to receive"); tint: Theme.solo; on: root.receiving; onToggled: root.receiving = true }
    }
    Text {
        x: 136; y: 5
        width: parent.width - x
        text: qsTr("VBAN sound for other computers. It is not encrypted.")
        color: Theme.quiet
        font.pixelSize: Theme.small
        elide: Text.ElideRight
    }
    Column {
        y: 32
        Repeater {
            model: 8
            Row {
                id: row
                required property int index
                readonly property string base: (root.receiving ? "net.in." : "net.out.") + (index + 1) + "."
                readonly property string word: root.words((root.streams[index] || {}).state)
                readonly property bool well: word === root.words("playing") || word === root.words("sending")
                function value(name) { return desk.values[(base + name).replace(/\./g, "_")] }
                height: 32
                spacing: 4
                Key { width: 34; height: 26; tint: Theme.busInk; on: row.value("on") === true; text: on ? qsTr("On") : qsTr("Off"); name: qsTr("Stream %1").arg(row.index + 1); onToggled: desk.set(row.base + "on", !on) }
                Entry { width: 80; maximum: 16; name: qsTr("Name of stream %1").arg(row.index + 1); placeholder: "Stream" + (row.index + 1); value: row.value("name") || ""; onEntered: (text) => desk.set(row.base + "name", text) }
                DevicePicker {
                    width: root.receiving ? 92 : 52
                    plain: true
                    name: root.receiving ? qsTr("Strip for stream %1").arg(row.index + 1) : qsTr("Bus for stream %1").arg(row.index + 1)
                    choices: root.receiving ? Theme.strips.map((s, i) => ({ name: s, description: Theme.stripTitles[i] })) : Theme.buses.map(b => ({ name: b, description: b }))
                    device: row.value(root.receiving ? "strip" : "bus") || ""
                    onChosen: (v) => desk.set(row.base + (root.receiving ? "strip" : "bus"), v)
                }
                Entry {
                    width: root.receiving ? 130 : 108
                    readonly property int port: root.receiving ? 6980 : row.value("port") || 6980
                    name: root.receiving ? qsTr("Only from this address") : qsTr("Address to send to")
                    placeholder: root.receiving ? qsTr("From anyone") : qsTr("To 192.168\u2026")
                    value: (row.value(root.receiving ? "from" : "to") || "") + (port === 6980 ? "" : ":" + port)
                    onEntered: (text) => {
                        if (root.receiving) return desk.set(row.base + "from", text)
                        const part = text.split(":")
                        desk.set(row.base + "to", part[0])
                        desk.set(row.base + "port", part.length > 1 ? Number(part[1]) : 6980)
                    }
                }
                DevicePicker { visible: !root.receiving; width: 54; plain: true; name: qsTr("Channels"); choices: Theme.channelCounts.map(c => ({ name: c.name, description: qsTr("%1 ch").arg(c.name) })); device: String(row.value("channels") || 2); onChosen: (v) => desk.set(row.base + "channels", Number(v)) }
                DevicePicker { visible: !root.receiving; width: 60; plain: true; name: qsTr("Sample size"); choices: root.formats; device: row.value("format") || "16-bit"; onChosen: (v) => desk.set(row.base + "format", v) }
                Text { width: root.receiving ? 104 : 60; height: 26; verticalAlignment: Text.AlignVCenter; text: row.word; color: row.well ? Theme.ink : row.word === root.words("waiting") ? Theme.quiet : Theme.alarm; font.pixelSize: Theme.small; elide: Text.ElideRight }
            }
        }
    }
    Row {
        y: 296
        spacing: 8
        visible: root.receiving
        Text { height: 26; verticalAlignment: Text.AlignVCenter; text: qsTr("Listens on UDP port"); color: Theme.quiet; font.pixelSize: Theme.small }
        Entry { width: 60; maximum: 5; name: qsTr("Port to listen on"); value: String(desk.values.net_port); onEntered: (text) => desk.set("net.port", Number(text)) }
        Text { height: 26; verticalAlignment: Text.AlignVCenter; text: qsTr("This computer: %1").arg(desk.addresses().join(", ") || qsTr("not connected")); color: Theme.quiet; font.pixelSize: Theme.small }
    }
    Text { visible: !root.receiving; y: 302; text: qsTr("For another port than 6980, add it to the address, as in 192.168.1.20:7000."); color: Theme.quiet; font.pixelSize: Theme.small }
}
