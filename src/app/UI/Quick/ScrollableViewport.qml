pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

ViewportScrollInput {
    id: input
    required property Flickable viewport
    property bool horizontalOnly: false
    readonly property bool directScrolling: gesture.scrolling
    anchors.fill: viewport
    contentSize: Qt.size(viewport.contentWidth, viewport.contentHeight)
    contentOffset: Qt.point(viewport.contentX - viewport.originX, viewport.contentY - viewport.originY)
    ScrollGesture {
        id: gesture
        viewport: input.viewport
        horizontalOnly: input.horizontalOnly
        onPanStarted: input.stop()
    }
    Component.onCompleted: bindViewport(viewport, horizontalOnly)
    onWheelStarted: if (horizontalOnly || viewport.flicking) viewport.cancelFlick()
    onHorizontalScrollRequested: value => viewport.contentX = viewport.originX + value
    onVerticalScrollRequested: value => viewport.contentY = viewport.originY + value
    Connections {
        target: input.viewport
        function onMovementStarted() { input.stop() }
        function onVisibleChanged() { if (!input.viewport.visible) input.stop() }
    }
}
