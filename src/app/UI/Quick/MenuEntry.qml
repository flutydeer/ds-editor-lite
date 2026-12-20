import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.MenuItem {
    id: entry
    // The menu drives hover through its own safe-path policy instead of
    // letting the control switch and close submenus as soon as the pointer
    // crosses another row.
    hoverEnabled: false
    readonly property int menuItemIndex: {
        const owner = menu
        if (!owner)
            return -1
        for (let i = 0; i < owner.count; ++i) {
            if (owner.itemAt(i) === entry)
                return i
        }
        return -1
    }
    HoverHandler {
        id: pointer
        blocking: false
        onHoveredChanged: {
            const owner = entry.menu
            if (!owner || typeof owner.itemHovered !== "function")
                return
            if (hovered)
                owner.itemHovered(entry.menuItemIndex, point.scenePosition)
            else
                owner.itemHoverLeft(entry.menuItemIndex, point.scenePosition)
        }
        onPointChanged: {
            const owner = entry.menu
            if (hovered && owner && typeof owner.itemPointerMoved === "function")
                owner.itemPointerMoved(entry.menuItemIndex, point.scenePosition)
        }
    }
}
