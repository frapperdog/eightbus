import QtQuick
import "."

// The processors of one strip or bus, the shared effects, or the extras.
FocusScope {
    id: root
    required property var stripColours
    property string owner: ""          // "strip.in1", "bus.A1", "effects" or "extras"
    signal closed()

    readonly property bool isBus: owner.startsWith("bus.")
    readonly property bool isStrip: owner.startsWith("strip.")
    readonly property string prefix: isBus || isStrip ? owner + "." : ""
    readonly property string who: owner.slice(owner.indexOf(".") + 1)
    readonly property int strip: isStrip ? Theme.strips.indexOf(who) : -1
    readonly property bool physical: strip >= 0 && strip < 5
    readonly property string title: isBus ? qsTr("Bus %1").arg(who) : owner === "extras" ? qsTr("Extras") : !isStrip ? qsTr("Effects") : desk.values["strip_" + who + "_label"] || Theme.stripTitles[strip] || ""
    readonly property var pages: isBus ? [qsTr("EQ"), qsTr("Channels"), qsTr("Output")]
        : physical ? [qsTr("Noise"), qsTr("Gate"), qsTr("Pitch"), qsTr("Comp"), qsTr("EQ"), qsTr("Output")]
        : isStrip ? [qsTr("Tone and output")] : owner === "extras" ? [qsTr("Scenes"), qsTr("Record"), qsTr("Network"), qsTr("MIDI"), qsTr("Hotkeys")] : [qsTr("Reverb"), qsTr("Echo")]
    property int page: 0
    readonly property string pageId: (isBus ? ["busEq", "channels", "busOutput"] : physical ? ["noise", "gate", "pitch", "comp", "eq", "output"]
        : isStrip ? ["virtual"] : owner === "extras" ? ["scenes", "record", "network", "midi", "hotkeys"] : ["reverb", "echo"])[page] || ""
    property int channel: -1           // of the bus EQ, -1 for all together
    onOwnerChanged: { page = 0; channel = -1 }

    function value(name) { return desk.values[(prefix + name).replace(/\./g, "_")] }
    function put(name, v) { desk.set(prefix + name, v) }
    function limiterText(v) { return v >= 12 ? qsTr("Off") : "" }
    function semitones(v) { return v === 0 ? qsTr("No change") : (v > 0 ? "+" : "\u2212") + Math.abs(v).toFixed(v % 1 ? 1 : 0) + " " + (Math.abs(v) === 1 ? qsTr("semitone") : qsTr("semitones")) }
    function side(v, low, high) { return v === 0 ? qsTr("Centre") : Math.round(Math.abs(v) * 100) + "% " + (v < 0 ? low : high) }

    Keys.onEscapePressed: closed()

    component Switch: Key {
        property string setting
        property string words
        width: 72
        height: 24
        tint: Theme.busInk
        on: root.value(setting) === true
        text: on ? qsTr("On") : qsTr("Off")
        name: words
        onToggled: root.put(setting, !on)
    }
    component Setting: SettingRow {
        property string setting
        width: parent ? parent.width : 0
        height: 29
        key: root.prefix + setting
    }
    component Heading: Text { height: 26; verticalAlignment: Text.AlignBottom; bottomPadding: 4; color: Theme.quiet; font.pixelSize: Theme.small }
    // How much of this strip goes to an effect, and whether its fader counts.
    component Send: Row {
        property string setting
        property string words
        width: parent.width
        spacing: 10
        Setting { width: parent.width - 100; setting: parent.setting; label: parent.words; name: qsTr("Send to %1").arg(parent.words); decimals: 1; describe: (v) => v === 0 ? qsTr("Off") : "" }
        Key {
            anchors.verticalCenter: parent.verticalCenter
            width: 90
            text: on ? qsTr("After fader") : qsTr("Before fader")
            name: qsTr("Send to %1 after the fader").arg(parent.words)
            tint: Theme.busInk
            on: root.value(parent.setting + ".post") === true
            onToggled: root.put(parent.setting + ".post", !on)
        }
    }
    component Sends: Column {
        width: parent.width
        // An effect nobody listens to is the easiest thing to get wrong here.
        readonly property bool unheard: ["reverb", "delay"].some(e => root.value("send." + e) > 0 && !Theme.buses.some(b => desk.values["bus_" + b + "_return_" + e] > 0))
        Heading {
            text: parent.unheard ? qsTr("Send to effects. Now open Effects at the top and choose a bus to hear them on.") : qsTr("Send to effects")
            color: parent.unheard ? Theme.solo : Theme.quiet
        }
        Send { setting: "send.reverb"; words: qsTr("Reverb") }
        Send { setting: "send.delay"; words: qsTr("Echo") }
    }
    // On which buses an effect is heard.
    component Returns: Column {
        id: returns
        property string effect
        width: parent.width
        Heading { text: qsTr("Heard on") }
        Grid {
            width: parent.width
            columns: 2
            flow: Grid.TopToBottom
            rows: 4
            columnSpacing: 16
            Repeater {
                model: Theme.buses
                Setting {
                    required property string modelData
                    width: (returns.width - 16) / 2
                    key: "bus." + modelData + ".return." + returns.effect
                    label: modelData
                    name: qsTr("Heard on %1").arg(modelData)
                    labelWidth: 34; valueWidth: 40
                    decimals: 1
                    describe: (v) => v === 0 ? qsTr("Off") : ""
                }
            }
        }
    }

    Rectangle { anchors.fill: parent; color: Theme.panel; radius: 6 }
    Rectangle { visible: root.isStrip; width: parent.width; height: 4; color: root.stripColours[Math.max(0, root.strip)] }
    Text {
        x: 14; y: 13
        width: 110
        text: root.title
        color: Theme.ink
        font.pixelSize: Theme.body
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }
    Row {
        id: tabs
        x: root.owner === "extras" ? 76 : 130; y: 10
        spacing: 4
        Repeater {
            model: root.pages
            Key {
                required property int index
                required property string modelData
                focus: index === 0
                text: modelData
                name: qsTr("Show %1").arg(modelData)
                tint: Theme.solo
                on: root.page === index
                onToggled: root.page = index
            }
        }
    }
    Key {
        objectName: "closeSound"
        anchors.right: parent.right
        anchors.rightMargin: 14
        y: 10
        text: qsTr("Close")
        name: qsTr("Close sound settings")
        onToggled: root.closed()
    }

    Loader {
        id: body
        x: 14; y: 44
        width: parent.width - 28
        height: parent.height - y - 8
        sourceComponent: root.owner === "" ? null : { noise: noisePage, gate: gatePage, pitch: pitchPage, comp: compPage, reverb: reverbPage, echo: echoPage, eq: eqPage, output: outputPage, virtual: virtualPage, scenes: scenesPage, record: recordPage, network: networkPage, midi: midiPage, hotkeys: hotkeysPage,
                           busEq: busEqPage, channels: channelsPage, busOutput: busOutputPage }[root.pageId]
    }

    Component { id: scenesPage; ScenesPage {} }
    Component { id: recordPage; RecordPage {} }
    Component { id: networkPage; NetworkPage {} }
    Component { id: midiPage; MidiPage {} }
    Component { id: hotkeysPage; HotkeysPage {} }
    Component {
        id: noisePage
        Column {
            Item { width: parent.width; height: 32; Switch { setting: "denoise.on"; words: qsTr("Noise removal") }
                Text { x: 84; y: 5; text: qsTr("Removes fans, hiss and hum, and keeps speech."); color: Theme.quiet; font.pixelSize: Theme.small } }
            Setting { setting: "denoise.amount"; label: qsTr("Amount"); decimals: 1; describe: (v) => v === 0 ? qsTr("Off") : v === 10 ? qsTr("All of it") : "" }
            Heading { height: 34; text: qsTr("While on, this strip is heard 30 ms later. Other strips are not delayed.") }
        }
    }
    Component {
        id: pitchPage
        Column {
            Item { width: parent.width; height: 32; Switch { setting: "pitch.on"; words: qsTr("Pitch") }
                Text { x: 84; y: 5; text: qsTr("Changes a voice. It works on one voice at a time, not on music."); color: Theme.quiet; font.pixelSize: Theme.small } }
            Setting { setting: "pitch.shift"; label: qsTr("Pitch"); decimals: 1; step: 1; valueWidth: 96; describe: root.semitones }
            Setting { setting: "pitch.formant"; label: qsTr("Formant"); decimals: 1; step: 1; valueWidth: 96; describe: root.semitones }
            Setting { setting: "pitch.mix"; label: qsTr("Mix"); unit: "%"; step: 5; valueWidth: 96 }
            Heading { height: 34; text: qsTr("Formant to the left sounds like a bigger person, to the right like a smaller one.") }
            Heading { height: 18; text: qsTr("While on, this strip is heard 22 ms later. Other strips are not delayed.") }
        }
    }
    Component {
        id: reverbPage
        Column {
            Setting { setting: "reverb.decay"; label: qsTr("Length"); unit: " s"; decimals: 1; spread: "octaves" }
            Setting { setting: "reverb.predelay"; label: qsTr("Starts after"); unit: " ms"; spread: "time" }
            Setting { setting: "reverb.damping"; label: qsTr("Brightness"); unit: " Hz"; spread: "octaves" }
            Returns { effect: "reverb" }
            Heading { height: 34; text: qsTr("Each strip decides how much it sends, on its Output page.") }
        }
    }
    Component {
        id: echoPage
        Column {
            Setting { setting: "delay.time.left"; label: qsTr("Left"); unit: " ms"; spread: "time" }
            Setting { setting: "delay.time.right"; label: qsTr("Right"); unit: " ms"; spread: "time" }
            Setting { setting: "delay.feedback"; label: qsTr("Repeats"); unit: "%"; step: 5 }
            Setting { setting: "delay.highpass"; label: qsTr("Less bass"); unit: " Hz"; spread: "octaves"; describe: (v) => v <= 20 ? qsTr("Off") : "" }
            Setting { setting: "delay.lowpass"; label: qsTr("Less treble"); unit: " Hz"; spread: "octaves"; describe: (v) => v >= 20000 ? qsTr("Off") : "" }
            Returns { effect: "delay" }
            Heading { height: 34; text: qsTr("Each strip decides how much it sends, on its Output page.") }
        }
    }
    Component {
        id: gatePage
        Column {
            Item { width: parent.width; height: 32; Switch { setting: "gate.on"; words: qsTr("Gate") }
                Text { x: 84; y: 5; text: qsTr("Turns this strip down while it is quiet."); color: Theme.quiet; font.pixelSize: Theme.small } }
            Setting { setting: "gate.threshold"; label: qsTr("Opens at"); unit: " dB" }
            Setting { setting: "gate.damping"; label: qsTr("Turns down"); unit: " dB" }
            Setting { setting: "gate.attack"; label: qsTr("Attack"); unit: " ms"; spread: "time" }
            Setting { setting: "gate.hold"; label: qsTr("Hold"); unit: " ms"; spread: "time" }
            Setting { setting: "gate.release"; label: qsTr("Release"); unit: " ms"; spread: "time" }
            Setting { setting: "gate.sidechain"; label: qsTr("Listens at"); unit: " Hz"; step: 50; valueWidth: 82; describe: (v) => v === 0 ? qsTr("Everything") : v < 100 ? "100 Hz" : "" }
        }
    }
    Component {
        id: compPage
        Column {
            Item { width: parent.width; height: 32; Switch { setting: "comp.on"; words: qsTr("Compressor") }
                Text { x: 84; y: 5; text: qsTr("Evens out loud and quiet moments."); color: Theme.quiet; font.pixelSize: Theme.small } }
            Setting { setting: "comp.threshold"; label: qsTr("Threshold"); unit: " dB" }
            Setting { setting: "comp.ratio"; label: qsTr("Ratio"); step: 0.5; describe: (v) => v.toFixed(1) + " : 1" }
            Setting { setting: "comp.knee"; label: qsTr("Softness"); step: 0.05; decimals: 2; describe: (v) => Math.round(v * 100) + "%" }
            Setting { setting: "comp.attack"; label: qsTr("Attack"); unit: " ms"; spread: "time" }
            Setting { setting: "comp.release"; label: qsTr("Release"); unit: " ms"; spread: "time" }
            Setting { setting: "comp.in"; label: qsTr("Input gain"); unit: " dB"; decimals: 1 }
            Setting { setting: "comp.out"; label: qsTr("Output gain"); unit: " dB"; decimals: 1 }
            Item { width: parent.width; height: 32
                Text { y: 7; text: qsTr("Automatic make-up gain"); color: Theme.ink; font.pixelSize: Theme.body }
                Switch { anchors.right: parent.right; y: 4; setting: "comp.makeup"; words: qsTr("Automatic make-up gain") } }
        }
    }
    Component {
        id: eqPage
        Item {
            Switch { setting: "eq.on"; words: qsTr("EQ") }
            Text { x: 84; y: 5; text: qsTr("Drag a point to shape the sound. Scroll on it to narrow it."); color: Theme.quiet; font.pixelSize: Theme.small }
            EqEditor { y: 30; width: parent.width; height: parent.height - y; prefixes: [root.owner + ".eq."] }
        }
    }
    Component {
        id: busEqPage
        Item {
            Switch { setting: "eq.on"; words: qsTr("EQ") }
            Row {
                anchors.right: parent.right
                spacing: 3
                Repeater {
                    model: [qsTr("All")].concat(Theme.channels)
                    Key {
                        required property int index
                        required property string modelData
                        width: 38
                        text: modelData
                        name: index === 0 ? qsTr("Edit all channels together") : qsTr("Edit channel %1").arg(modelData)
                        tint: Theme.solo
                        on: root.channel === index - 1
                        onToggled: root.channel = index - 1
                    }
                }
            }
            EqEditor {
                y: 30; width: parent.width; height: parent.height - y
                prefixes: (root.channel < 0 ? Theme.channels : [Theme.channels[root.channel]]).map(c => root.owner + ".eq." + c + ".")
            }
        }
    }
    Component {
        id: channelsPage
        Column {
            Item { width: parent.width; height: 24
                Text { x: 44; text: qsTr("Level"); color: Theme.quiet; font.pixelSize: Theme.small }
                Text { x: parent.width / 2 + 12; text: qsTr("Delay"); color: Theme.quiet; font.pixelSize: Theme.small } }
            Repeater {
                model: Theme.channels
                Row {
                    required property string modelData
                    width: parent.width
                    Setting { width: parent.width / 2; setting: "trim." + modelData; label: modelData; name: qsTr("%1 level").arg(modelData); labelWidth: 44; unit: " dB"; decimals: 1 }
                    Setting { width: parent.width / 2; setting: "delay." + modelData; label: ""; name: qsTr("%1 delay").arg(modelData); labelWidth: 12; unit: " ms"; spread: "time"; decimals: 1 }
                }
            }
        }
    }
    Component {
        id: outputPage
        Column {
            Item { width: parent.width; height: 34
                Text { y: 5; text: qsTr("Mono"); color: Theme.ink; font.pixelSize: Theme.body }
                Switch { x: 86; setting: "mono"; words: qsTr("Mono") } }
            Setting { setting: "pan.x"; label: qsTr("Balance"); step: 0.05; decimals: 2; valueWidth: 82; describe: (v) => root.side(v, qsTr("left"), qsTr("right")) }
            Setting { setting: "limiter.ceiling"; label: qsTr("Limiter"); unit: " dB"; decimals: 1; describe: root.limiterText }
            Sends {}
        }
    }
    Component {
        id: virtualPage
        Column {
            Setting { setting: "eq3.low"; label: qsTr("Bass"); unit: " dB"; decimals: 1 }
            Setting { setting: "eq3.mid"; label: qsTr("Middle"); unit: " dB"; decimals: 1 }
            Setting { setting: "eq3.high"; label: qsTr("Treble"); unit: " dB"; decimals: 1 }
            Item { width: parent.width; height: 14 }
            Item { width: parent.width; height: 34
                Text { y: 5; text: qsTr("Mono"); color: Theme.ink; font.pixelSize: Theme.body }
                Switch { x: 86; setting: "mono"; words: qsTr("Mono") } }
            Setting { setting: "pan.x"; label: qsTr("Balance"); step: 0.05; decimals: 2; valueWidth: 82; describe: (v) => root.side(v, qsTr("left"), qsTr("right")) }
            Setting { setting: "pan.y"; label: qsTr("Depth"); step: 0.05; decimals: 2; valueWidth: 82; describe: (v) => root.side(v, qsTr("rear"), qsTr("front")) }
            Setting { setting: "limiter.ceiling"; label: qsTr("Limiter"); unit: " dB"; decimals: 1; describe: root.limiterText }
            Sends {}
        }
    }
    Component {
        id: busOutputPage
        Column {
            spacing: 6
            Text { text: qsTr("Surround sound on stereo speakers"); color: Theme.ink; font.pixelSize: Theme.body }
            Row {
                spacing: 4
                Repeater {
                    model: [{ mode: "auto", words: qsTr("Automatic") }, { mode: "direct", words: qsTr("Keep channels as they are") }, { mode: "downmix-a", words: qsTr("Fold to stereo") }, { mode: "downmix-b", words: qsTr("Fold, favour speech") }]
                    Key {
                        required property var modelData
                        text: modelData.words
                        tint: Theme.busInk
                        on: root.value("mode") === modelData.mode
                        onToggled: root.put("mode", modelData.mode)
                    }
                }
            }
            Item { width: parent.width; height: 34
                Text { y: 11; text: qsTr("Mono"); color: Theme.ink; font.pixelSize: Theme.body }
                Switch { x: 86; y: 8; setting: "mono"; words: qsTr("Mono") } }
            Item { width: parent.width; height: 34
                Text { y: 11; text: qsTr("Limiter"); color: Theme.ink; font.pixelSize: Theme.body }
                Switch { x: 86; y: 8; setting: "limiter.on"; words: qsTr("Limiter") }
                Text { x: 170; y: 13; text: qsTr("Stops this bus from going over the ceiling."); color: Theme.quiet; font.pixelSize: Theme.small } }
            Setting { setting: "limiter.ceiling"; label: qsTr("Ceiling"); unit: " dB"; decimals: 1 }
        }
    }
}
