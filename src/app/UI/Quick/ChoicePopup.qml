pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQml.Models
import DsEditor.Controls
import DsEditor.Theme

Basic.Popup {
    id: dropdown
    required property ChoiceControl selector
    property real optionsWidth: 0
    FontMetrics {
        id: metrics
        font: dropdown.selector.font
        property real widestLabel: -1
        onFontChanged: widestLabel = -1
    }
    Connections {
        target: dropdown.selector
        function onModelChanged() { metrics.widestLabel = -1 }
        function onCountChanged() { metrics.widestLabel = -1 }
        function onTextRoleChanged() { metrics.widestLabel = -1 }
    }
    Connections {
        target: dropdown.selector.model instanceof AbstractItemModel ? dropdown.selector.model : null
        function onDataChanged() { metrics.widestLabel = -1 }
        function onModelReset() { metrics.widestLabel = -1 }
        function onLayoutChanged() { metrics.widestLabel = -1 }
    }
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
        // Only the text measurement survives moves between screens and changes in padding.
        if (metrics.widestLabel < 0) {
            let widest = 0
            for (let i = 0; i < selector.count; ++i)
                widest = Math.max(widest, metrics.advanceWidth(selector.textAt(i)))
            metrics.widestLabel = Math.ceil(widest)
        }
        const naturalWidth = metrics.widestLabel + 2 * selector.optionMetrics.labelInset
                             + leftPadding + rightPadding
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
