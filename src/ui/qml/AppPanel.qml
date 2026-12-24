import QtQuick
import QtQuick.Controls.Basic
import "."

// The apps that play sound and where each one goes, and the assignments that are remembered.
Rectangle {
    id: root
    required property var stripColours
    color: Theme.panel
    radius: 6

    AppProfile { id: editor }
    function editProfile(row) { editor.edit(row) }
    property bool showSaved: false
    property int filter: 0          // all apps, in the mixer, not in the mixer
    property bool grouped: false
    property var opened: ({})       // the apps whose streams are listed
    readonly property string query: search.typed.trim().toLowerCase()

    // Where an app can play. "default" leaves it to the desktop.
    readonly property var places: [0, 1, 2].map(i => {
        const label = desk.values["strip_v" + (i + 1) + "_label"]
        return { place: "v" + (i + 1), text: "V" + (i + 1) + (label ? " " + label : ""), colour: root.stripColours[5 + i] }
    }).concat({ place: "default", text: qsTr("Default"), colour: "#7d8796" })
    function placeColour(place) { return (places.find(p => p.place === place) || { colour: Theme.quiet }).colour }
    function placeName(place) { return (places.find(p => p.place === place) || { text: qsTr("Mixed") }).text }

    // ---- What plays now, by app
    readonly property var apps: {
        const saved = new Set(desk.savedApps.map(a => a.app))
        const byKey = new Map()
        for (const s of desk.apps) {
            const key = s.app || "stream " + s.id
            if (!byKey.has(key)) byKey.set(key, { app: s.app, name: s.name || qsTr("Unknown app"), image: "", saved: saved.has(s.app), streams: [] })
            const app = byKey.get(key)
            app.image = app.image || s.image
            app.streams.push(s)
        }
        return Array.from(byKey.values()).map(a => describe(a)).sort((a, b) => a.name.localeCompare(b.name) || a.uid.localeCompare(b.uid))
    }
    function placeOf(stream) { return stream.strip || "default" }
    function routeNote(streams) {
        const failed = streams.filter(s => s.route === "unconfirmed").length
        if (failed) return streams.length === 1 ? qsTr("Unconfirmed") : qsTr("%1 unconfirmed").arg(failed)
        if (streams.some(s => s.route === "moving")) return qsTr("Moving…")
        return ""
    }
    function streamNote(s) { return s.mute ? qsTr("Muted") : s.playing ? qsTr("Playing") : qsTr("Paused") }
    // A row for the whole app. Its streams' rows have the same fields.
    function describe(a) {
        const first = a.streams[0], many = a.streams.length > 1
        const place = placeOf(first)
        return {
            uid: "app " + (a.app || first.id), kind: "app", app: a.app, stream: -1, name: a.name, image: a.image, saved: a.saved,
            streams: a.streams, count: a.streams.length, media: many ? "" : first.media,
            note: routeNote(a.streams) || (many ? qsTr("%1 streams").arg(a.streams.length)
                  : first.media && first.media !== a.name ? first.media : streamNote(first)),
            place: a.streams.every(s => placeOf(s) === place) ? place : "mixed",
            movable: a.streams.some(s => s.movable !== false),
            mute: a.streams.every(s => s.mute),
            volume: Math.max(...a.streams.map(s => s.volume)),
            open: false
        }
    }
    function describeStream(a, s, number) {
        return {
            uid: "stream " + s.id, kind: "stream", app: a.app, stream: s.id, name: s.media || qsTr("Stream %1").arg(number), image: a.image, saved: a.saved,
            streams: [s], count: 1, media: s.media, note: routeNote([s]) || streamNote(s), place: placeOf(s), movable: s.movable !== false, mute: s.mute, volume: s.volume, open: false
        }
    }
    readonly property var rows: {
        const has = (text) => text.toLowerCase().includes(query)
        const wanted = apps.filter(a => {
            const inside = a.streams.some(s => s.strip)
            return (filter === 0 || (filter === 1) === inside) && (query === "" || has(a.name) || a.streams.some(s => has(s.media || "")))
        })
        const list = []
        const add = (a) => {
            // Searching for a stream shows it.
            const open = a.count > 1 && (opened[a.app] === true || (query !== "" && !has(a.name)))
            list.push(Object.assign({}, a, { open }))
            if (open) a.streams.forEach((s, i) => list.push(describeStream(a, s, i + 1)))
        }
        if (!grouped) wanted.forEach(add)
        else for (const place of places.map(p => p.place).concat("mixed")) {
            const here = wanted.filter(a => a.place === place)
            if (here.length) list.push({ uid: "head " + place, kind: "head", place, name: placeName(place) })
            here.forEach(add)
        }
        return list
    }
    readonly property var savedRows: desk.savedApps
        .map(a => ({ uid: a.app, kind: "saved", app: a.app, name: a.name, image: a.image, place: a.strip, running: a.running }))
        .filter(a => query === "" || a.name.toLowerCase().includes(query))
        .sort((a, b) => a.name.localeCompare(b.name) || a.app.localeCompare(b.app))

    // Rows keep their identity while the list changes, so a slider being dragged, an open menu
    // and the keyboard stay with their app.
    component Rows: ListModel {
        property var facts: ({})
        function follow(list) {
            const next = {}
            for (const row of list) next[row.uid] = row
            facts = next
            for (let i = count - 1; i >= 0; --i) if (!next[get(i).uid]) remove(i)
            for (let i = 0; i < list.length; ++i) {
                if (i < count && get(i).uid === list[i].uid) continue
                let at = i + 1
                while (at < count && get(at).uid !== list[i].uid) ++at
                if (at < count) move(at, i, 1)
                else insert(i, { uid: list[i].uid, kind: list[i].kind })
            }
        }
    }
    Rows { id: playing }
    Rows { id: remembered }
    onRowsChanged: playing.follow(rows)
    onSavedRowsChanged: remembered.follow(savedRows)
    Component.onCompleted: { playing.follow(rows); remembered.follow(savedRows) }

    // ---- What the user does
    property var undo: null
    property string notice: ""
    function offerUndo(text, run, id, move = null) {
        undo = { text, run, id, move }
        notice = ""
        undoEnds.restart()
    }
    Timer { id: undoEnds; interval: 12000; onTriggered: { root.undo = null; root.notice = "" } }
    Connections {
        target: desk
        function onRunningChanged() {
            if (!desk.running) { root.undo = null; root.notice = "" }
        }
        function onAppReply(id, error, skipped, total) {
            if (editor.request === id || (root.undo && root.undo.id !== id)) return
            if (error) {
                root.undo = null
                root.notice = qsTr("Could not apply change (%1).").arg(error)
            } else if (skipped) {
                root.notice = qsTr("%1 of %2 streams could not be moved.").arg(skipped).arg(total)
            }
            if (root.notice) undoEnds.restart()
        }
    }
    function moveText(move) {
        const now = move.before.map(b => desk.apps.find(s => s.id === b.id && s.serial === b.serial))
        if (now.some(s => !s)) return qsTr("A stream ended. Check the current route.")
        if (now.some(s => s.route === undefined)) return qsTr("Move requested. Update the mixer to verify.")
        const linked = now.filter(s => s.target === move.place && s.route === "connected").length
        if (linked === now.length) return qsTr("%1 connected to %2.").arg(move.name).arg(placeName(move.place))
        if (now.some(s => s.route === "unconfirmed" && s.target === move.place))
            return qsTr("%1 of %2 streams confirmed.").arg(linked).arg(now.length)
        return qsTr("Moving %1 to %2…").arg(move.name).arg(placeName(move.place))
    }
    function toggleOpen(app) { opened = Object.assign({}, opened, { [app]: !opened[app] }) }
    function send(row, place) {
        const before = row.streams.map(s => ({ id: s.id, serial: s.serial, place: placeOf(s), movable: s.movable }))
        const savedPlace = row.stream < 0 && row.saved ? desk.savedApps.find(a => a.app === row.app)?.strip : undefined
        const whole = row.stream < 0 && row.app !== ""
        const id = desk.run("app.move", whole ? { app: row.app, strip: place }
                           : { stream: before[0].id, serial: before[0].serial, strip: place })
        offerUndo("", () => {
            if (savedPlace) desk.run("app.remember", { app: row.app, strip: savedPlace })
            else if (whole && row.place !== "mixed") return desk.run("app.move", { app: row.app, strip: row.place })
            for (const s of before) {
                if (s.movable === false || s.place === savedPlace) continue
                if (desk.apps.some(a => a.id === s.id && a.serial === s.serial))
                    desk.run("app.move", { stream: s.id, serial: s.serial, strip: s.place })
            }
        }, id, { before, place, name: row.name })
    }
    function remember(row) {
        if (row.saved) forget(row)
        else if (row.place !== "mixed" && row.app !== "") {
            const id = desk.run("app.remember", { app: row.app, strip: row.place })
            offerUndo(qsTr("%1 will always start in %2.").arg(row.name).arg(placeName(row.place)), () => desk.run("app.forget", { app: row.app }), id)
        }
    }
    function forget(row) {
        const place = desk.savedApps.find(a => a.app === row.app)?.strip
        if (!place) return
        const id = desk.run("app.forget", { app: row.app })
        offerUndo(qsTr("%1 is no longer remembered.").arg(row.name), () => desk.run("app.remember", { app: row.app, strip: place }), id)
    }
    function changeSaved(row, place) {
        const id = desk.run("app.remember", { app: row.app, strip: place })
        offerUndo(qsTr("%1 will always start in %2.").arg(row.name).arg(placeName(place)), () => desk.run("app.remember", { app: row.app, strip: row.place }), id)
    }
    function rememberLevel(row, field, value) {
        if (row && row.kind === "app" && row.streams[0]?.profile?.[field] !== undefined)
            desk.run("app.level", { app: row.app, field, value })
    }
    function mute(row, on) {
        for (const s of row.streams) desk.set("app." + s.id + ".mute", on)
        rememberLevel(row, "mute", on)
    }
    function volumesOf(row) { return row.streams.map(s => ({ id: s.id, volume: s.volume })) }
    function setVolume(streams, volume, row) {
        const loudest = Math.max(...streams.map(s => s.volume))
        for (const s of streams) desk.set("app." + s.id + ".volume", loudest > 0 ? s.volume * volume / loudest : volume)
        rememberLevel(row, "volume", volume)
    }

    // ---- Dragging an app onto a strip. The window shows where it can go and sets dropPlace.
    property var dragged: null      // the row being dragged
    property point dragAt           // in this panel
    property string dropPlace: ""
    property bool canDrop: true     // a virtual strip is on screen
    function drag(row, item, x, y) { dragAt = item.mapToItem(root, x, y); if (!dragged) { dragged = row; menu.close() } }
    function cancelDrag() { dragged = null }
    function drop() {
        const row = dragged, place = dropPlace
        dragged = null
        if (row && place !== "" && place !== row.place) send(row, place)
    }

    // ---- The right-click menu
    function openMenu(row, item, x, y) { menu.row = row; menu.popup(item, x, y) }
    Menu {
        id: menu
        objectName: "appMenu"
        property var row: ({ kind: "", name: "", place: "", saved: false, mute: false, movable: false, app: "", streams: [] })
        width: 234; padding: 6
        margins: 8
        background: Rectangle { radius: 8; color: Theme.panel; border.color: Theme.line }
        component Send: ActionItem {
            required property int slot
            readonly property var target: root.places[slot]
            dotted: true; dot: target.colour
            text: qsTr("Send to %1").arg(target.text)
            marked: menu.row.place === target.place
            enabled: menu.row.movable
            onTriggered: root.send(menu.row, target.place)
        }
        Send { slot: 0 }
        Send { slot: 1 }
        Send { slot: 2 }
        Send { slot: 3 }
        MenuSeparator { contentItem: Rectangle { implicitHeight: 1; color: Theme.line; opacity: 0.5 } }
        ActionItem {
            dotted: true
            visible: menu.row.kind === "app"
            enabled: menu.row.saved || (menu.row.place !== "mixed" && menu.row.app !== "")
            text: qsTr("Remember assignment"); marked: menu.row.saved
            onTriggered: root.remember(menu.row)
        }
        ActionItem { dotted: true; text: qsTr("Mute"); marked: menu.row.mute; onTriggered: root.mute(menu.row, !menu.row.mute) }
        ActionItem { dotted: true; text: qsTr("Reset volume to 100%"); onTriggered: root.setVolume(menu.row.streams.map(s => ({ id: s.id, volume: 0 })), 100, menu.row) }
        ActionItem {
            visible: menu.row.kind === "app"
            enabled: !!desk.profilesAvailable && !!menu.row.app
            objectName: "editProfile"
            dotted: true; text: qsTr("App preferences…")
            onTriggered: root.editProfile(menu.row)
        }
    }

    // ---- What is on screen
    Row {
        id: tabs
        x: 12; y: 10; spacing: 4
        Key { objectName: "showPlaying"; height: 26; text: qsTr("Playing"); name: qsTr("Show apps that play now"); tint: Theme.busInk; on: !root.showSaved; onToggled: root.showSaved = false }
        Key {
            objectName: "showSaved"; height: 26
            text: desk.savedApps.length ? qsTr("Saved %1").arg(desk.savedApps.length) : qsTr("Saved")
            name: qsTr("Show remembered apps"); tint: Theme.busInk; on: root.showSaved; onToggled: root.showSaved = true
        }
    }
    Entry {
        id: search
        objectName: "appSearch"
        anchors { left: tabs.right; leftMargin: 8; right: tools.visible ? tools.left : parent.right; rightMargin: tools.visible ? 8 : 12 }
        y: 10
        draft: true
        placeholder: qsTr("Search apps")
        maximum: 64
    }
    Row {
        id: tools
        visible: !root.showSaved
        anchors { right: parent.right; rightMargin: 12 }
        y: 10; spacing: 4
        Key {
            objectName: "appFilter"; height: 26; width: 88
            text: [qsTr("All apps"), qsTr("In mixer"), qsTr("Not in mixer")][root.filter]
            name: qsTr("Apps to show: %1").arg(text)
            Accessible.role: Accessible.Button
            tint: Theme.busInk; on: root.filter > 0
            onToggled: root.filter = (root.filter + 1) % 3
        }
        Key { objectName: "appGroup"; height: 26; text: qsTr("Group"); name: qsTr("Group apps by where they play"); tint: Theme.busInk; on: root.grouped; onToggled: root.grouped = !root.grouped }
    }

    component List: ListView {
        id: view
        // Between the keys and the footer.
        x: 4; y: 42; width: parent.width - 8; height: parent.height - y - 30
        clip: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: false
        ScrollBar.vertical: ScrollBar { policy: view.contentHeight > view.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
        // Follow the keyboard.
        readonly property Item focused: Window.activeFocusItem
        onFocusedChanged: {
            for (let i = focused; i; i = i.parent) {
                if (i.parent !== contentItem) continue
                positionViewAtIndex(indexAt(1, i.y + 1), ListView.Contain)
                return
            }
        }
    }
    List {
        id: list
        objectName: "appList"
        visible: !root.showSaved
        model: playing
        delegate: Loader {
            id: holder
            required property string uid
            required property string kind
            readonly property var facts: playing.facts[uid]
            property var last: null       // while the row is on its way out
            onFactsChanged: if (facts) last = facts
            width: ListView.view.width - 12
            Component.onCompleted: {
                last = facts
                if (kind === "head") setSource("AppGroupHead.qml", { panel: root, row: Qt.binding(() => holder.last) })
                else setSource("AppRow.qml", { panel: root, row: Qt.binding(() => holder.last) })
            }
        }
    }
    List {
        id: savedList
        objectName: "savedList"
        visible: root.showSaved
        model: remembered
        delegate: SavedAppRow {
            id: savedRow
            required property string uid
            property var last: remembered.facts[uid]
            width: ListView.view.width - 12
            panel: root
            row: remembered.facts[uid] || blank
            readonly property var blank: ({ app: "", name: "", image: "", place: "default", running: false })
        }
    }
    Text {
        objectName: "appsEmpty"
        visible: root.showSaved ? savedList.count === 0 : list.count === 0
        x: 14; y: 52; width: parent.width - 28
        wrapMode: Text.WordWrap
        text: !desk.running ? qsTr("Start the mixer to see apps here.")
            : root.query !== "" ? (root.showSaved ? qsTr("No remembered app matches that search.") : qsTr("No app matches that search."))
            : root.showSaved ? qsTr("Nothing is remembered yet. Press the bookmark next to an app, and it will always start in that strip.")
            : root.filter > 0 && root.apps.length ? qsTr("No apps here right now.") : qsTr("Nothing is playing right now.")
        color: Theme.quiet
        font.pixelSize: Theme.body
    }
    Item {
        id: footer
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 14; rightMargin: 12 }
        height: 30
        Text {
            objectName: "appsHint"
            width: parent.width - (undoKey.visible ? undoKey.width + 10 : 0)
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: root.notice || (root.undo ? (root.undo.move ? root.moveText(root.undo.move) : root.undo.text)
                : root.showSaved ? qsTr("Remembered apps return to their strip by themselves, even with this window closed.")
                : root.canDrop ? qsTr("Drag an app onto V1, V2 or V3, or choose a strip from its list.")
                : qsTr("Choose a strip from an app\u2019s list."))
            color: Theme.quiet
            font.pixelSize: Theme.small
        }
        Key {
            id: undoKey
            objectName: "appUndo"
            visible: root.undo !== null
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: qsTr("Undo"); accent: true
            Accessible.role: Accessible.Button
            onToggled: { const last = root.undo; root.undo = null; root.notice = ""; last.run() }
        }
    }
}
