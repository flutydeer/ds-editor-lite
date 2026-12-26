import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.MenuItem {
    id: entry
    readonly property bool activeRow: enabled && (highlighted || pressed)
    // Popup.Window synthesizes a click on a highlighted row for drag-to-select.
    // A directly pressed row already owns its release, including on rapid reopen.
    onPressedChanged: {
        if (pressed && highlighted)
            highlighted = false
        else if (!pressed && menu?.itemAt(menu.currentIndex) === entry)
            highlighted = true
    }
    // Menu advances the current index on entry to an enabled row. Clear it
    // on pointer exit, except when crossing into the row's open submenu.
    onHoveredChanged: {
        if (!hoverEnabled || !menu?.visible)
            return
        if ((hovered && !enabled) || (!hovered && activeRow && !subMenu?.visible))
            menu.currentIndex = -1
    }
}
