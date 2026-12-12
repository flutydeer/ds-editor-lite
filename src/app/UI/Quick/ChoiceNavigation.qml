pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: navigation
    required property bool popupVisible
    required property Item popupContent
    required property int currentIndex
    required property int highlightedIndex
    property bool keyboardPreview: false
    property bool keyboardInput: false
    readonly property int displayedIndex: keyboardPreview && highlightedIndex >= 0
                                          ? highlightedIndex : currentIndex
    property point lastPointerPosition

    onPopupVisibleChanged: {
        keyboardInput = false
        keyboardPreview = false
    }
    onHighlightedIndexChanged: if (keyboardInput) keyboardPreview = true

    Keys.onPressed: event => {
        const character = event.text.charCodeAt(0)
        keyboardInput = popupVisible && (event.key === Qt.Key_Up || event.key === Qt.Key_Down
                        || event.key === Qt.Key_Home || event.key === Qt.Key_End
                        || (character > 32 && character !== 127))
        event.accepted = false
    }
    Keys.onReleased: event => {
        keyboardInput = false
        event.accepted = false
    }

    HoverHandler {
        parent: navigation.popupContent ?? navigation
        enabled: navigation.popupVisible
        onPointChanged: {
            const pos = point.scenePosition
            const previous = navigation.lastPointerPosition
            if (pos.x !== previous.x || pos.y !== previous.y) {
                navigation.lastPointerPosition = pos
                navigation.keyboardInput = false
                navigation.keyboardPreview = false
            }
        }
    }
}
