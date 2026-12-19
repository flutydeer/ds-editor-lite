pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Theme

Basic.Menu {
    id: menu
    property var openingPosition: null
    property bool prewarming: false
    property bool prewarmed: false
    popupType: Basic.Popup.Window
    font: ControlStyle.controlFont
    padding: 6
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

    function openBelow(anchor: Item) {
        openAt(anchor, PopupWindowStyle.below(anchor, Qt.size(width, height)))
    }

    function openAt(anchor: Item, position: point) {
        openingPosition = anchor.mapToGlobal(position)
        popup(anchor, position)
    }
    function prewarm(anchor: Item): bool {
        if (!anchor || prewarming || prewarmed)
            return false
        const rendered = PopupWindowStyle.warmUpPopup(menu, anchor)
        prewarmed = rendered
        return rendered
    }
    function warmUpChildren(): void {
        if (!prewarming)
            return
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            const sub = item ? item.subMenu : null
            if (sub && typeof sub.prewarm === "function" && !sub.prewarmed) {
                const ignored = sub.prewarm(item)
            }
        }
    }
}
