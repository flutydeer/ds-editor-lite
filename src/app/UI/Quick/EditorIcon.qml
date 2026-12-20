pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "Viewport.js" as Viewport

PixelAlignedFrame {
    id: icon
    property string glyph
    property color tint: Theme.iconPrimary
    property url source
    property int side: UiMetrics.iconSize
    property alias mirror: image.mirror
    implicitWidth: side
    implicitHeight: side
    Image {
        id: image
        readonly property real dpr: Screen.devicePixelRatio
        // Keep the SVG raster at native resolution, including at fractional scale.
        x: icon.pixelBounds.x + Viewport.aligned((icon.width - icon.implicitWidth) / 2, dpr)
        y: icon.pixelBounds.y + Viewport.aligned((icon.height - icon.implicitHeight) / 2, dpr)
        width: icon.glyph ? sourceSize.width / dpr : Viewport.aligned(icon.implicitWidth, dpr)
        height: icon.glyph ? sourceSize.height / dpr : Viewport.aligned(icon.implicitHeight, dpr)
        source: icon.glyph ? "image://editor-icons/" + icon.glyph + "/"
                           + icon.implicitWidth + "x" + icon.implicitHeight + "/"
                           + icon.tint.toString().slice(1) + "/" + dpr : icon.source
    }
}
