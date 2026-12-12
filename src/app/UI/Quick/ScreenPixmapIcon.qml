pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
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
    PixelAlignedImage {
        readonly property real dpr: Math.fround(Screen.devicePixelRatio)
        readonly property point origin: Geometry.screenOrigin(cell, cell.originRoot, cell.rootOrigin)
        readonly property real pixelX: (origin.x + (cell.width - cell.side) / 2) * dpr
        readonly property real pixelY: (origin.y + (cell.height - cell.side) / 2) * dpr
        readonly property bool aligned: cell.nativeSvg || cell.nativeIcon
        readonly property int padding: aligned ? 0 : 1
        originRoot: cell.originRoot
        rootOrigin: cell.rootOrigin
        x: (cell.width - cell.side) / 2 - padding / dpr
        y: (cell.height - cell.side) / 2 - padding / dpr
        width: (aligned ? Math.round(cell.side * dpr) : Math.ceil(cell.side * dpr) + 2) / dpr
        height: width
        source: !cell.glyph ? ""
              : cell.nativeSvg ? Icons.svg(cell.glyph, cell.tint, dpr, cell.side)
              : cell.nativeIcon ? Icons.source(cell.glyph, cell.tint, dpr, cell.side)
              : Icons.atPoint(cell.glyph, cell.tint, dpr, cell.side, pixelX, pixelY)
    }
}
