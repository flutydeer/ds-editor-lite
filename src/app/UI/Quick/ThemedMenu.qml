pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Theme

Basic.Menu {
    id: menu
    property var openingPosition: null
    popupType: Basic.Popup.Window
    padding: 6
    background: PopupSurface {
        popup: menu
        initialPosition: menu.openingPosition
        color: Theme.surfacePopup
        outline: Theme.controlBorderDefault
    }

    function openBelow(anchor: Item) {
        openAt(anchor, PopupWindowStyle.below(anchor, Qt.size(width, height)))
    }

    function openAt(anchor: Item, position: point) {
        openingPosition = anchor.mapToGlobal(position)
        popup(anchor, position)
    }
}
