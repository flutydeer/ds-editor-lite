pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Theme
import "MenuFactory.js" as MenuFactory

Basic.Menu {
    id: menu
    property var openingPosition: null
    popupType: Basic.Popup.Item
    transformOrigin: Item.TopLeft
    font: ControlStyle.controlFont
    padding: 6
    readonly property var windowItem: parent ? parent.Window.window : null
    width: Math.min(implicitWidth, windowItem ? Math.max(0, windowItem.width - 16) : implicitWidth)
    height: Math.min(implicitHeight, windowItem ? Math.max(0, windowItem.height - 16) : implicitHeight)

    property int hoveredIndex: -1
    property int pendingHoverIndex: -1
    property point pointerPosition: Qt.point(0, 0)
    property point safeOrigin: Qt.point(0, 0)
    property bool pointerInSubmenu: false
    property var hoverTimer: null
    readonly property int submenuOpenDelay: 225

    Component.onCompleted: {
        if (!hoverTimer) {
            hoverTimer = MenuFactory.createHoverTimer(menu)
            if (hoverTimer)
                hoverTimer.triggered.connect(menu.commitHover)
        }
        menu.aboutToShow.connect(menu.resetHover)
        menu.aboutToHide.connect(menu.resetHover)
    }

    implicitWidth: {
        let widest = 0
        for (let i = 0; i < count; ++i)
            widest = Math.max(widest, itemAt(i)?.implicitWidth ?? 0)
        return Math.ceil(widest) + leftPadding + rightPadding
    }
    background: PopupSurface {
        popup: menu
        initialPosition: menu.openingPosition
    }
    enter: Transition {
        NumberAnimation {
            property: "opacity"; from: 0; to: 1
            duration: Math.round(120 * PopupWindowStyle.motionScale)
            easing.type: Easing.OutCubic
        }
    }

    function resetHover() {
        if (hoverTimer)
            hoverTimer.stop()
        hoveredIndex = -1
        pendingHoverIndex = -1
        pointerInSubmenu = false
    }
    function openSubmenuIndex(): int {
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.subMenu && item.subMenu.visible)
                return i
        }
        return -1
    }
    function submenuSceneRect(index: int): rect {
        const item = itemAt(index)
        const submenu = item ? item.subMenu : null
        if (!submenu)
            return Qt.rect(0, 0, 0, 0)
        const surface = submenu.background ?? submenu.contentItem
        if (!surface)
            return Qt.rect(0, 0, 0, 0)
        const origin = surface.mapToItem(null, 0, 0)
        return Qt.rect(origin.x, origin.y, surface.width, surface.height)
    }
    function submenuContains(position: point): bool {
        const index = openSubmenuIndex()
        if (index < 0)
            return false
        const rect = submenuSceneRect(index)
        return position.x >= rect.x - 2 && position.x <= rect.x + rect.width + 2
               && position.y >= rect.y - 2 && position.y <= rect.y + rect.height + 2
    }
    function safeTriangleContains(position: point, openIndex: int): bool {
        const rect = submenuSceneRect(openIndex)
        if (rect.width <= 0 || rect.height <= 0)
            return false
        const a = safeOrigin
        const edge = rect.x - 2
        const b = Qt.point(edge, rect.y)
        const c = Qt.point(edge, rect.y + rect.height)
        const d1 = (b.x - a.x) * (position.y - a.y) - (b.y - a.y) * (position.x - a.x)
        const d2 = (c.x - b.x) * (position.y - b.y) - (c.y - b.y) * (position.x - b.x)
        const d3 = (a.x - c.x) * (position.y - c.y) - (a.y - c.y) * (position.x - c.x)
        const hasNegative = d1 < 0 || d2 < 0 || d3 < 0
        const hasPositive = d1 > 0 || d2 > 0 || d3 > 0
        return !(hasNegative && hasPositive) || submenuContains(position)
    }
    function prepareSubmenu(index: int) {
        const item = itemAt(index)
        if (item && item.subMenu && typeof item.subMenu.ensureEntries === "function")
            item.subMenu.ensureEntries()
    }
    function itemHovered(index: int, position: point) {
        if (index < 0 || index >= count)
            return
        const item = itemAt(index)
        if (!item || !item.enabled)
            return
        hoveredIndex = index
        pointerPosition = position
        const openIndex = openSubmenuIndex()
        if (openIndex >= 0) {
            if (index === openIndex) {
                pointerInSubmenu = false
                pendingHoverIndex = -1
                safeOrigin = position
                if (hoverTimer)
                    hoverTimer.stop()
                return
            }
            if (!pointerInSubmenu && safeTriangleContains(position, openIndex)) {
                pendingHoverIndex = -1
                if (hoverTimer)
                    hoverTimer.stop()
                return
            }
            pointerInSubmenu = false
            pendingHoverIndex = index
            if (hoverTimer)
                hoverTimer.restart()
            return
        }
        pendingHoverIndex = index
        if (item.subMenu) {
            currentIndex = index
            safeOrigin = position
            if (hoverTimer)
                hoverTimer.restart()
        } else {
            pendingHoverIndex = -1
            if (hoverTimer)
                hoverTimer.stop()
            currentIndex = index
        }
    }
    function itemHoverLeft(index: int, position: point) {
        if (hoveredIndex === index)
            hoveredIndex = -1
        pointerPosition = position
        const openIndex = openSubmenuIndex()
        if (index === currentIndex) {
            if (openIndex >= 0) {
                if (submenuContains(position))
                    pointerInSubmenu = true
                return
            }
            if (itemAt(index)?.subMenu) {
                if (hoverTimer && hoverTimer.running && pendingHoverIndex === index) {
                    hoverTimer.stop()
                    pendingHoverIndex = -1
                    currentIndex = -1
                }
            } else {
                currentIndex = -1
            }
        }
    }
    function itemPointerMoved(index: int, position: point) {
        pointerPosition = position
        const openIndex = openSubmenuIndex()
        if (openIndex >= 0 && index === currentIndex) {
            if (pendingHoverIndex >= 0) {
                pendingHoverIndex = -1
                if (hoverTimer)
                    hoverTimer.stop()
            }
            pointerInSubmenu = false
            safeOrigin = position
        } else if (openIndex < 0 && index === currentIndex) {
            safeOrigin = position
        }
    }
    function commitHover() {
        const index = pendingHoverIndex
        pendingHoverIndex = -1
        if (index < 0 || index >= count)
            return
        const item = itemAt(index)
        if (!item || !item.enabled)
            return
        const openIndex = openSubmenuIndex()
        if (openIndex >= 0 && openIndex !== index) {
            const previous = itemAt(openIndex)
            if (previous && previous.subMenu)
                previous.subMenu.close()
        }
        pointerInSubmenu = false
        currentIndex = index
        if (item.subMenu) {
            prepareSubmenu(index)
            safeOrigin = pointerPosition
            if (!item.subMenu.visible)
                item.subMenu.open()
        }
    }

    function openBelow(anchor: Item) {
        openAt(anchor, PopupWindowStyle.below(anchor, Qt.size(width, height)))
    }

    function openAt(anchor: Item, position: point) {
        openingPosition = anchor.mapToGlobal(position)
        const window = anchor.Window.window
        if (!window) {
            popup(anchor, position)
            return
        }
        const margin = 8
        const origin = anchor.mapToItem(window.contentItem, position)
        const x = Math.max(margin, Math.min(origin.x, window.width - width - margin))
        const y = Math.max(margin, Math.min(origin.y, window.height - height - margin))
        popup(anchor, anchor.mapFromItem(window.contentItem, Qt.point(x, y)))
    }
}
