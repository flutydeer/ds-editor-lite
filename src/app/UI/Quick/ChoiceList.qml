pragma ComponentBehavior: Bound
import QtQuick

ListView {
    id: options
    required property ChoiceControl selector
    clip: true
    implicitHeight: contentHeight
    model: selector.popup.visible ? selector.delegateModel : null
    currentIndex: selector.highlightedIndex
    readonly property bool directScrolling: scrollInput.directScrolling
    ScrollableViewport {
        id: scrollInput
        parent: options.parent
        anchors.rightMargin: -options.selector.popup.rightPadding
        viewport: options
        rowHeight: options.count > 0 ? options.contentHeight / options.count : 0
    }
}
