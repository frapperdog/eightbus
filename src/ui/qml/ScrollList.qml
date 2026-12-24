import QtQuick
import QtQuick.Controls.Basic
import "."

// Rows that scroll, and that follow the keyboard.
Flickable {
    id: root
    default property alias rows: column.data
    clip: true
    contentHeight: column.height
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar { policy: root.contentHeight > root.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
    readonly property Item focused: Window.activeFocusItem
    onFocusedChanged: {
        for (let i = focused; i; i = i.parent) {
            if (i !== column) continue
            const top = focused.mapToItem(column, 0, 0).y
            contentY = Math.max(0, Math.min(Math.max(contentY, top + focused.height + 4 - height), top - 4))
            return
        }
    }
    Column { id: column; width: root.width - 10 }
}
