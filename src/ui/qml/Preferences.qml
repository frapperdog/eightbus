import QtQuick
import QtQuick.Window
import "."

Window {
    id: prefs
    objectName: "preferences"
    title: qsTr("Eightbus settings")
    width: 694; height: 422
    minimumWidth: 678; minimumHeight: 406
    color: Theme.ground
    flags: Qt.Dialog
    modality: Qt.WindowModal
    signal openPanel(string panel)
    property int page: 0
    property string failure: ""
    readonly property var pages: [qsTr("General"), qsTr("Appearance"), qsTr("Metering"), qsTr("Audio"), qsTr("Controls"), qsTr("About")]
    readonly property bool formatKnown: desk.running && desk.audio && desk.sampleRate > 0 && desk.quantum > 0
    function save(key, n) {
        failure = desk.option(key, n) ? "" : qsTr("Could not save this setting. Check permissions and the installed app.")
    }
    Shortcut { sequence: "Escape"; enabled: prefs.visible; onActivated: prefs.close() }
    component Note: Text {
        width: parent.width
        color: Theme.quiet; font.pixelSize: 12; lineHeight: 1.25
        wrapMode: Text.WordWrap; textFormat: Text.PlainText
    }
    component Line: Item {
        required property string label
        property string info: ""
        width: parent.width; height: 40
        Text { text: parent.label; color: Theme.ink; font.pixelSize: Theme.body; anchors.verticalCenter: parent.verticalCenter }
        Text {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            font.family: Theme.mono; font.pixelSize: Theme.body; color: Theme.ink
            text: parent.info; textFormat: Text.PlainText
        }
        Rectangle { width: parent.width; height: 1; anchors.bottom: parent.bottom; color: Theme.line; opacity: 0.4 }
    }
    component Choice: Line {
        id: row
        required property string option
        property var numbers: [0,1]
        property var labels: [qsTr("Off"),qsTr("On")]
        Row {
            spacing: 4
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            Repeater {
                model: row.labels
                Key {
                    required property int index
                    required property string modelData
                    text: modelData; name: row.label + " " + text
                    objectName: row.option + row.numbers[index]
                    tint: Theme.busInk
                    on: desk.preferences[row.option] === row.numbers[index]
                    onToggled: prefs.save(row.option, row.numbers[index])
                }
            }
        }
    }
    Text { x: 20; y: 22; text: qsTr("Settings"); color: Theme.ink; font.pixelSize: 18; font.bold: true }
    Column {
        x: 16; y: 68; spacing: 7
        Repeater {
            model: prefs.pages
            Key {
                required property int index
                required property string modelData
                width: 122; height: 33; textSize: Theme.body
                text: modelData; tint: Theme.busInk
                on: prefs.page === index
                onToggled: prefs.page = index
            }
        }
    }
    Rectangle {
        x: 156; y: 16; width: parent.width - x - 16; height: parent.height - 74
        radius: 7; color: Theme.panel
        Text { x: 20; y: 17; text: prefs.pages[prefs.page]; font.pixelSize: 17; font.bold: true; color: Theme.ink }
        Item {
            x: 20; y: 52; width: parent.width - 40; height: parent.height - y
            Column {
                width: parent.width; visible: prefs.page === 0; spacing: 8
                Choice { label: qsTr("Open window at login"); option: "login" }
                Choice { label: qsTr("Start minimised at login"); option: "minimise" }
                Choice { label: qsTr("Close to system tray"); option: "tray" }
                Choice { label: qsTr("Confirm before stopping the mixer"); option: "confirmStop" }
                Note { text: qsTr("Click the tray icon or launch Eightbus again to reopen the window. Without a system tray, closing exits the window.") }
                Note { text: qsTr("Quit Eightbus exits the interface only. Use Stop mixer to stop audio.") }
            }
            Column {
                width: parent.width; visible: prefs.page === 1; spacing: 12
                Choice { label: qsTr("Mixer scale"); option: "scale"; numbers: [80,90,100,110,125,150]; labels: numbers.map(n => n + "%") }
                Note { text: qsTr("The mixer scales down automatically when there is less room. Enlarge the main window for higher scale settings.") }
                Row {
                    spacing: 10
                    Key { text: qsTr("Strip colours"); height: 30; accent:true; onToggled: { prefs.close(); prefs.openPanel("colours") } }
                    Key { text: qsTr("Mixer layout"); height: 30; accent:true; onToggled: { prefs.close(); prefs.openPanel("layout") } }
                }
                Note { text: qsTr("Colours follow strips, faders and routes. Signal meters always use green, amber and red.") }
            }
            Column {
                width: parent.width; visible: prefs.page === 2; spacing: 8
                Choice { label: qsTr("Peak hold"); option: "hold"; numbers:[0,500,1000,2000,5000]; labels:["Off","0.5 s","1 s","2 s","5 s"] }
                Choice { label: qsTr("Decay (dB/s)"); option: "decay"; numbers:[10,20,30,40]; labels:numbers.map(String) }
                Choice { label: qsTr("Clear clip warning"); option: "clip"; numbers:[0,2,5,10]; labels:["Manual","2 s","5 s","10 s"] }
                Note { text: qsTr("Click a peak readout to clear it immediately. Automatic reset starts after the last full-scale reading.") }
                Row {
                    spacing: 16
                    Repeater {
                        model: ["Below −6 dBFS", "−6 to 0 dBFS", "0 dBFS and above"]
                        Row {
                            required property int index
                            required property string modelData
                            spacing: 6
                            Rectangle { width: 7; height: 12; radius: 1; color: ["#56d58a","#ffc457","#ff595e"][parent.index] }
                            Text { text:parent.modelData; color:Theme.ink; font.pixelSize:Theme.small }
                        }
                    }
                }
            }
            Column {
                width: parent.width; visible: prefs.page === 3; spacing: 7
                Line { label: "PipeWire"; info: desk.running && desk.audio ? qsTr("Connected") : qsTr("Offline") }
                Line { label: qsTr("Sample rate"); info: prefs.formatKnown ? desk.sampleRate + " Hz" : "—" }
                Line { label: qsTr("Buffer size"); info: prefs.formatKnown ? desk.quantum + qsTr(" frames") : "—" }
                Line { label: qsTr("One buffer"); info: prefs.formatKnown ? (1000 * desk.quantum / desk.sampleRate).toFixed(2) + " ms" : "—" }
                Note { text: prefs.formatKnown ? qsTr("Last audio cycle reported by the mixer. Device, processing and round-trip delays are additional.") : qsTr("Waiting for audio format data. If you upgraded, restart the updated mixer when convenient.") }
            }
            Column {
                width: parent.width; visible: prefs.page === 4; spacing: 10
                Choice { label: qsTr("Fader wheel step"); option:"wheel"; numbers:[1,5,10,20,30]; labels:numbers.map(n => n/10 + " dB") }
                Choice { label: qsTr("Shift + wheel or arrows"); option:"fine"; numbers:[1,2,5]; labels:numbers.map(n => n/10 + " dB") }
                Note { text: qsTr("Right-click a strip for processing, fader, naming and visibility shortcuts. Copy between two physical inputs or two virtual strips.") }
                Note { text: qsTr("Double-click a gain value or press F2 on a fader to type a level. Double-click the handle to return to 0 dB.") }
            }
            Column {
                width: parent.width; visible: prefs.page === 5; spacing: 12
                Row {
                    spacing: 12
                    Image { width: 44; height: 44; sourceSize: Qt.size(96,96); source: "qrc:/eightbus/eightbus.svg" }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: "Eightbus"; font.bold: true; font.pixelSize: 20; color: Theme.ink }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: Qt.application.version; font.pixelSize: 14; color: Theme.quiet }
                }
                Line { label:qsTr("Licence"); info:"GPL-3.0-only" }
                Note { text:desk.systemInfo }
                Note { text:qsTr("Virtual mixing console for Linux and PipeWire. Copyright © 2026 frapperdog.") }
                Key { text: "github.com/frapperdog/eightbus"; accent:true; height:30; onToggled:Qt.openUrlExternally("https://github.com/frapperdog/eightbus") }
            }
        }
    }
    Text { x: 18; y: parent.height - 37; color: prefs.failure ? Theme.alarm : Theme.quiet; font.pixelSize: Theme.small; text: prefs.failure || qsTr("Changes save automatically.") }
    Key { x: parent.width - 98; y: parent.height - 42; width: 82; height: 28; text: qsTr("Done"); accent:true; onToggled:prefs.close() }
}
