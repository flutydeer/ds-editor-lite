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
        readonly property point originOffset: Geometry.originOffset(label.originRoot, label.rootOrigin)
        readonly property point snap: Geometry.snapOffset(Qt.point(label.screenOrigin.x - glyphMargin,
                                                                    label.screenOrigin.y - glyphMargin),
                                                          originOffset, dpr)
        x: snap.x - glyphMargin
        y: snap.y - glyphMargin
        width: label.width + 2 * glyphMargin
        height: label.height + 2 * glyphMargin
        pixelOffset: Geometry.paintOffset(originOffset, snap, dpr,
                                          label.alignToScenePixelCenters)
        transform: Scale {
            xScale: Geometry.paintedTextureScale(raster.width, raster.dpr)
            yScale: Geometry.paintedTextureScale(raster.height, raster.dpr)
        }
    }
}
