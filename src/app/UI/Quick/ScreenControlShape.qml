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
        readonly property real dpr: Math.fround(Screen.devicePixelRatio)
        readonly property real margin: Math.round(dpr) / dpr
        readonly property point nominal: Geometry.screenOrigin(shape, shape.originRoot, shape.rootOrigin)
        readonly property point originOffset: Geometry.originOffset(shape.originRoot, shape.rootOrigin)
        readonly property point snap: Geometry.snapOffset(nominal, originOffset, dpr)
        x: snap.x - margin
        y: snap.y - margin
        width: parent.width + 2
        height: parent.height + 2
        fill: shape.fill
        underlay: shape.underlay
        circle: shape.circle
        radius: shape.radius
        rightRadius: shape.rightRadius
        inset: shape.inset
        // Keep the border's coverage fixed as the whole control moves.
        pixelOffset: Qt.point(margin - 1, margin - 1)
        transform: Scale {
            xScale: Geometry.paintedTextureScale(raster.width, raster.dpr)
            yScale: Geometry.paintedTextureScale(raster.height, raster.dpr)
        }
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
