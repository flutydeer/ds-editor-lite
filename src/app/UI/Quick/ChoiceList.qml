pragma ComponentBehavior: Bound
import QtQuick

ListView {
    id: options
    required property ChoiceControl selector
    clip: true
    implicitHeight: contentHeight
    model: selector.popup.visible ? selector.delegateModel : null
    currentIndex: selector.highlightedIndex
    ViewportOverlayBar {
        viewport: options
        geometryHost: options.parent
    }
}
