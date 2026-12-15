pragma ComponentBehavior: Bound
import QtQuick
import "EditorIcons.js" as Icons
import "Viewport.js" as Viewport

Item {
    id: icon
    required property string glyph
    required property color tint
    property int side: 16
    implicitWidth: side
    implicitHeight: side
    Image {
        // Resolve half-pixel ties in the cell's local coordinates.
        readonly property real dpr: Screen.devicePixelRatio
        x: Viewport.aligned((icon.width - width) / 2, dpr)
        y: Viewport.aligned((icon.height - height) / 2, dpr)
        width: icon.side
        height: width
        source: icon.glyph ? Icons.source(icon.glyph, icon.tint, dpr, icon.side) : ""
    }
}
