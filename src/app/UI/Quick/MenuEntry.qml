import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.MenuItem {
    // Menu advances the current index on entry to an enabled row. Clear it
    // on pointer exit, except when crossing into the row's open submenu.
    onHoveredChanged: {
        if (!hoverEnabled || !menu?.visible)
            return
        if ((hovered && !enabled) || (!hovered && highlighted && !subMenu?.visible))
            menu.currentIndex = -1
    }
}
