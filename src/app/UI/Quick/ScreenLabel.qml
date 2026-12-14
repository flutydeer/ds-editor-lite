pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Item {
    id: label
    property alias text: raster.text
    property alias font: raster.labelFont
    property alias color: raster.color
    property alias horizontalAlignment: raster.horizontalAlignment
    property alias verticalAlignment: raster.verticalAlignment
    property alias elide: raster.elide
    property alias backgroundColor: raster.surface
    property alias wrap: raster.wrap
    property alias mnemonicFlags: raster.mnemonicFlags
    property alias platformMnemonicFlags: raster.platformMnemonicFlags
    property alias clipGlyphs: raster.clipGlyphs
    property alias layeredBackground: raster.layeredBackground
    property bool alignToScenePixelCenters: false
    required property Item originRoot
    required property point rootOrigin
    readonly property point screenOrigin: Geometry.screenOrigin(label, originRoot, rootOrigin)
    implicitWidth: raster.implicitWidth
    implicitHeight: raster.implicitHeight

    ScreenLabelRaster {
        id: raster
        readonly property real dpr: Math.fround(Screen.devicePixelRatio)
        readonly property real margin: Math.round(glyphMargin * dpr) / dpr
        readonly property point originOffset: Geometry.originOffset(label.originRoot, label.rootOrigin)
        readonly property point snap: Geometry.snapOffset(label.screenOrigin, originOffset, dpr)
        x: snap.x - margin
        y: snap.y - margin
        width: label.width + 2 * glyphMargin
        height: label.height + 2 * glyphMargin
        // Moving the texture must not shift the glyphs inside it.
        pixelOffset: Geometry.paintOffset(originOffset,
                                          Qt.point(glyphMargin - margin, glyphMargin - margin),
                                          dpr, label.alignToScenePixelCenters)
        transform: Scale {
            xScale: Geometry.paintedTextureScale(raster.width, raster.dpr)
            yScale: Geometry.paintedTextureScale(raster.height, raster.dpr)
        }
    }
}
