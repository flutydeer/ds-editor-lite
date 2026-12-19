pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Theme

Basic.Popup {
    id: dropdown
    required property ChoiceControl selector
    property bool prewarming: false
    property bool prewarmed: false
    property real optionsWidth: 0
    FontMetrics { id: metrics; font: dropdown.selector.font }
    popupType: PopupWindowStyle.usesNativeFrame(Theme.surfacePopup) ? Basic.Popup.Window : Basic.Popup.Item
    y: selector.height
    implicitWidth: Math.max(selector.width, optionsWidth)
    height: implicitHeight
    padding: 4
    function placement(): point {
        const point = PopupWindowStyle.below(selector, Qt.size(width, height))
        return Qt.point(point.x, point.y + (point.y >= selector.height ? -1 : 1))
    }
    onAboutToShow: {
        // Measure on demand, including labels that are outside the ListView viewport.
        let widest = 0
        for (let i = 0; i < selector.count; ++i)
            widest = Math.max(widest, metrics.advanceWidth(selector.textAt(i)))
        const naturalWidth = Math.ceil(widest) + 2 * selector.optionMetrics.labelInset + leftPadding + rightPadding
        const separate = popupType === Basic.Popup.Window
        const limit = separate ? selector.Screen.desktopAvailableWidth
                               : selector.Window.width - Math.max(0, leftMargin) - Math.max(0, rightMargin)
        optionsWidth = Math.min(naturalWidth, limit)
        if (separate) {
            const point = placement()
            x = point.x
            y = point.y
        }
    }
    // A non-activating parent is skipped when Qt sends keys to the top popup.
    // Forward navigation to its combo while the workspace keeps native focus.
    focus: !!(selector.Window.window?.flags & Qt.WindowDoesNotAcceptFocus)
    contentItem: ChoiceList {
        selector: dropdown.selector
        highlightMoveDuration: 0
        focus: dropdown.focus
        Keys.forwardTo: dropdown.focus ? [selector] : []
    }
    background: PopupSurface {
        popup: dropdown
        initialPosition: Window.window && dropdown.popupType === Basic.Popup.Window
                       ? dropdown.selector.mapToGlobal(dropdown.placement()) : null
    }
}
