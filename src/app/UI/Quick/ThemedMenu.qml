pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Theme

Basic.Menu {
    id: menu
    property var openingPosition: null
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

    property var pendingAction: null
    function afterClose(action) {
        if (visible)
            pendingAction = action
        else
            action()
    }
    onClosed: {
        const action = pendingAction
        pendingAction = null
        if (action) action()
    }

    function openBelow(anchor: Item) {
        openAt(anchor, PopupWindowStyle.below(anchor, Qt.size(width, height)))
    }

    function openAt(anchor: Item, position: point) {
        openingPosition = anchor.mapToGlobal(position)
        popup(anchor, position)
    }
}
