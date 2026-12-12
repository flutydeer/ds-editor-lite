pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry

Item {
    id: pane
    anchors.fill: parent
    required property int axisWidth
    required property int toolbarHeight
    readonly property point windowOrigin: Geometry.screenOrigin(pane, null, Qt.point(0, 0))
    readonly property real rasterScale: Screen.devicePixelRatio
    required property QtObject controller
    Component.onCompleted: controller.attachPanes(axis, canvas, toolbar)
    onWindowOriginChanged: controller.syncQuickOrigins()
    onRasterScaleChanged: controller.syncQuickOrigins()

    Item {
        id: toolbar
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: Math.min(pane.toolbarHeight, pane.height)
    }
    Item {
        id: axis
        anchors { top: toolbar.bottom; left: parent.left; bottom: parent.bottom }
        width: Math.min(pane.axisWidth, pane.width)
    }
    Item {
        id: canvas
        anchors { top: toolbar.bottom; left: axis.right; right: parent.right; bottom: parent.bottom }
    }
}
