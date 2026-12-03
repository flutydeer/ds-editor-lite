pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry

Item {
    id: cell
    required property Item originRoot
    required property point rootOrigin
    required property string glyph
    required property color tint
    property int side: 16
    property bool nativeSvg: false
    property bool nativeIcon: false
    implicitWidth: side
    implicitHeight: side

    // Scaled pixmaps preserve the remaining fraction inside the texture's padding.
    Image {
        readonly property real dpr: Math.fround(Screen.devicePixelRatio)
        readonly property point origin: Geometry.screenOrigin(cell, cell.originRoot, cell.rootOrigin)
        readonly property real pixelX: (origin.x + (cell.width - cell.side) / 2) * dpr
        readonly property real pixelY: (origin.y + (cell.height - cell.side) / 2) * dpr
        readonly property int deviceLeft: Math.round(pixelX)
        readonly property int deviceTop: Math.round(pixelY)
        readonly property bool aligned: cell.nativeSvg || cell.nativeIcon
        readonly property int padding: aligned ? 0 : 1
        x: (deviceLeft - padding - Math.round(cell.rootOrigin.x * dpr)) / dpr - (origin.x - cell.rootOrigin.x)
        y: (deviceTop - padding - Math.round(cell.rootOrigin.y * dpr)) / dpr - (origin.y - cell.rootOrigin.y)
        width: (aligned ? Math.round(cell.side * dpr) : Math.ceil(cell.side * dpr) + 2) / dpr
        height: width
        readonly property string sampling: cell.nativeSvg ? "/svg" : cell.nativeIcon ? "" : "/point/" +
                            (Math.round((pixelX - deviceLeft) * 64) / 64) + "/" +
                            (Math.round((pixelY - deviceTop) * 64) / 64)
        source: cell.glyph ? "image://editor-icons/" + cell.glyph + "/" + cell.side + "/"
                             + cell.tint.toString().slice(1) + "/" + dpr + sampling : ""
        smooth: false
    }
}
