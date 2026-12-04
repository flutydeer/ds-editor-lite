pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Item {
    id: shape
    required property Item originRoot
    required property point rootOrigin
    required property color fill
    property color underlay: "transparent"
    property alias backdrop: raster.backdrop
    property alias stroke: raster.stroke
    property alias bottomStroke: raster.bottomStroke
    property alias squareEdges: raster.squareEdges
    property alias strokeEdges: raster.strokeEdges
    property color focusColor: "transparent"
    property real radius: 4
    property real rightRadius: radius
    property real inset: 0
    property bool circle: false

    ScreenShapeRaster {
        id: raster
        visible: shape.fill.a > 0 || shape.underlay.a > 0 || stroke.a > 0 || hasBackdrop
        readonly property point nominal: Geometry.screenOrigin(shape, shape.originRoot, shape.rootOrigin)
        readonly property point renderOffset: Geometry.renderOffset(shape.originRoot, shape.rootOrigin)
        readonly property point snap: Geometry.snapOffset(Qt.point(nominal.x - 1, nominal.y - 1),
                                                         renderOffset, Screen.devicePixelRatio)
        x: -1 + snap.x
        y: -1 + snap.y
        width: parent.width + 2
        height: parent.height + 2
        fill: shape.fill
        underlay: shape.underlay
        circle: shape.circle
        radius: shape.radius
        rightRadius: shape.rightRadius
        inset: shape.inset
        pixelOffset: Geometry.paintOffset(renderOffset, snap, Screen.devicePixelRatio)
    }
    Rectangle {
        anchors.fill: parent
        visible: shape.focusColor.a > 0
        border.width: 1
        border.color: shape.focusColor
        radius: shape.radius
        color: "transparent"
    }
}
