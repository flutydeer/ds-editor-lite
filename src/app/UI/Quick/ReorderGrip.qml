pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: grip
    required property ListView view
    required property QtObject reorder
    required property real rowHeight
    required property real scrollOffset
    property bool previewTouch: false
    property int cursorShape: Qt.OpenHandCursor
    signal rowPressed(int row)

    Binding {
        target: grip.reorder
        property: "viewport"
        value: Qt.rect(0, grip.scrollOffset, grip.view.width, grip.view.height)
        restoreMode: Binding.RestoreNone
    }
    HoverHandler { cursorShape: grip.cursorShape }
    TapHandler {
        gesturePolicy: TapHandler.WithinBounds
        onPressedChanged: if (pressed) {
            grip.view.cancelFlick()
            const content = grip.view.contentItem.mapFromItem(null, point.scenePosition)
            const row = grip.view.indexAt(content.x, content.y)
            if (row >= 0)
                grip.rowPressed(row)
        }
    }
    DragHandler {
        target: null
        onGrabChanged: (transition, point) => {
            const position = grip.view.mapFromItem(null, point.scenePosition)
            if (transition === PointerDevice.GrabExclusive) {
                const start = grip.view.mapFromItem(null, point.scenePressPosition)
                const content = grip.view.contentItem.mapFromItem(null, point.scenePressPosition)
                const showPreview = grip.previewTouch || centroid.device.type === PointerDevice.Mouse
                grip.reorder.begin(start, grip.rowHeight,
                    showPreview ? grip.view.itemAt(content.x, content.y) : null)
                grip.reorder.move(position)
            } else if (transition === PointerDevice.UngrabExclusive) {
                grip.reorder.finish(position)
            } else if (transition === PointerDevice.CancelGrabExclusive) {
                grip.reorder.cancel()
            }
        }
        onTranslationChanged: if (active)
            grip.reorder.move(grip.view.mapFromItem(null, centroid.scenePosition))
    }
}
