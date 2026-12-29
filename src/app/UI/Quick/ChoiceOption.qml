pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import QtQuick.Controls.Basic as Basic
import DsEditor.Theme

Basic.ItemDelegate {
    id: option
    required property ChoiceControl selector
    required property int index
    required property var modelData
    readonly property bool selected: index === selector.displayedIndex
    property bool pointerOver: hovered
    readonly property color fill: selected ? Theme.listSelectionFill
                                  : enabled && pointerOver ? Theme.controlFillHover : "transparent"
    readonly property color foreground: !enabled ? Theme.controlForegroundDisabled
                                        : selected ? Theme.listSelectionForeground : Theme.textPrimary
    width: selector.popup.availableWidth
    text: selector.textRole ? modelData[selector.textRole] : modelData
    enabled: index !== selector.excludedIndex && (!selector.enabledRole || modelData[selector.enabledRole])
    highlighted: selector.highlightedIndex === index
    // ComboBox scrolls hovered delegates into view, which interrupts native flicks,
    // direct wheel gestures and their rebounds.
    hoverEnabled: !ListView.view?.moving && !ListView.view?.directScrolling
    font: selector.font
    rightPadding: leftPadding
    background: Rectangle { color: option.fill; radius: UiMetrics.fieldRadius }
}
