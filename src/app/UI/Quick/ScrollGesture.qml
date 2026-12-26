pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

DirectScrollInput {
    id: gesture
    required property Flickable viewport
    // Observe the press before an interactive delegate accepts it. The
    // handlers stay passive until a pen crosses the drag threshold.
    parent: viewport
    anchors.fill: parent
    z: 1
    property bool handleWheel: true
    readonly property real minimumX: viewport.originX - viewport.leftMargin
    readonly property real minimumY: viewport.originY - viewport.topMargin
    readonly property real rangeX: viewport.flickableDirection === Flickable.VerticalFlick ? 0
        : Math.max(0, viewport.contentWidth + viewport.leftMargin + viewport.rightMargin - viewport.width)
    readonly property real rangeY: viewport.flickableDirection === Flickable.HorizontalFlick ? 0
        : Math.max(0, viewport.contentHeight + viewport.topMargin + viewport.bottomMargin - viewport.height)
    maximum: viewport.interactive ? Qt.point(rangeX, rangeY) : Qt.point(0, 0)
    position: Qt.point(Math.max(0, Math.min(rangeX, viewport.contentX - minimumX)),
                       Math.max(0, Math.min(rangeY, viewport.contentY - minimumY)))
    Component.onCompleted: bind(viewport, handleWheel)
    onRangeXChanged: reset()
    onRangeYChanged: reset()
    onPanStarted: if (viewport.flicking) viewport.cancelFlick()
    onPositionRequested: offset => {
        if (rangeX > 0)
            viewport.contentX = minimumX + offset.x
        if (rangeY > 0)
            viewport.contentY = minimumY + offset.y
    }

    // Keep the initiating device through the native flick and its rebound.
    property bool directDrag: false
    PointHandler {
        onActiveChanged: {
            if (active) {
                gesture.reset()
                gesture.directDrag = point.device.type === PointerDevice.TouchScreen
            } else if (!gesture.viewport.moving) {
                gesture.directDrag = false
            }
        }
    }
    // ScrollView filters the pen's promoted mouse move. Take over only once
    // the drag threshold is crossed, leaving taps and child drag handlers alone.
    DragHandler {
        target: null
        enabled: gesture.viewport.interactive && (gesture.rangeX > 0 || gesture.rangeY > 0)
        acceptedDevices: PointerDevice.Stylus | PointerDevice.Airbrush
        acceptedPointerTypes: PointerDevice.Pen
        acceptedButtons: Qt.LeftButton
        grabPermissions: PointerHandler.CanTakeOverFromItems | PointerHandler.ApprovesTakeOverByAnything
        xAxis.enabled: gesture.rangeX > 0
        yAxis.enabled: gesture.rangeY > 0
        onTranslationChanged: delta => gesture.panBy(Qt.point(delta.x, delta.y), Qt.ScrollUpdate)
        onActiveChanged: if (!active) gesture.panBy(Qt.point(0, 0), Qt.ScrollEnd)
    }
    Binding {
        target: gesture.viewport
        property: "boundsBehavior"
        value: gesture.directDrag && (gesture.rangeX > 0 || gesture.rangeY > 0)
               ? Flickable.DragAndOvershootBounds : Flickable.StopAtBounds
    }
    Connections {
        target: gesture.viewport
        function onMovementEnded() { gesture.directDrag = false }
        function onVisibleChanged() { if (!gesture.viewport.visible) gesture.reset() }
        function onWindowChanged() { gesture.reset() }
        function onEnabledChanged() { if (!gesture.viewport.enabled) gesture.reset() }
        function onInteractiveChanged() { if (!gesture.viewport.interactive) gesture.reset() }
    }
    Connections {
        target: gesture.viewport.Window.window
        function onActiveChanged() { if (!target.active) gesture.reset() }
    }
}
