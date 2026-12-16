pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Theme

Basic.Popup {
    id: dropdown
    required property ChoiceControl selector
    popupType: PopupWindowStyle.usesNativeFrame(Theme.surfacePopup) ? Basic.Popup.Window : Basic.Popup.Item
    y: selector.height
    implicitWidth: selector.width
    height: implicitHeight
    padding: 4
    function placement(): point {
        const point = PopupWindowStyle.below(selector, Qt.size(width, height))
        return Qt.point(point.x, point.y + (point.y >= selector.height ? -1 : 1))
    }
    onAboutToShow: if (popupType === Basic.Popup.Window) {
        const point = placement()
        x = point.x
        y = point.y
    }
    contentItem: ChoiceList { selector: dropdown.selector; highlightMoveDuration: 0 }
    background: PopupSurface {
        popup: dropdown
        initialPosition: Window.window && dropdown.popupType === Basic.Popup.Window
                       ? dropdown.selector.mapToGlobal(dropdown.placement()) : null
    }
}
