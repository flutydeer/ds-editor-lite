pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

ViewportScrollInput {
    id: input
    required property Flickable viewport
    property bool horizontalOnly: false
    anchors.fill: viewport
    contentSize: Qt.size(viewport.contentWidth, viewport.contentHeight)
    contentOffset: Qt.point(viewport.contentX, viewport.contentY)
    Component.onCompleted: bindViewport(viewport, horizontalOnly)
    onWheelStarted: if (horizontalOnly || viewport.flicking) viewport.cancelFlick()
    onHorizontalScrollRequested: value => viewport.contentX = value
    onVerticalScrollRequested: value => viewport.contentY = value
    Connections {
        target: input.viewport
        function onMovementStarted() { input.stop() }
        function onVisibleChanged() { if (!input.viewport.visible) input.stop() }
    }
}
