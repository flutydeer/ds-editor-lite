import QtQuick
import QtQuick.Shapes
import DsEditor.Controls
import DsEditor.Theme

PixelAlignedFrame {
    id: frame
    required property color fill
    required property bool editing
    property color stroke: Theme.controlBorderDefault
    property real radius: UiMetrics.fieldRadius
    property real rightRadius: radius
    readonly property real inset: stroke.a ? 0.5 : 0

    component Edge: ShapePath {
        strokeWidth: 1
        capStyle: frame.radius && frame.rightRadius ? ShapePath.SquareCap : ShapePath.FlatCap
        fillColor: "transparent"
    }
    component Corner: PathAngleArc {
        property bool right: false
        property bool bottom: false
        readonly property real outer: right ? frame.rightRadius : frame.radius
        centerX: right ? frame.width - outer : outer
        centerY: bottom ? frame.height - radiusY - 0.5 : radiusY + 0.5
        radiusX: Math.max(0, outer - 0.5)
        radiusY: radiusX
        moveToStart: false
    }
    Shape {
        x: frame.pixelBounds.x
        y: frame.pixelBounds.y
        width: frame.width
        height: frame.height
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: -1
            fillColor: frame.fill
            PathRectangle {
                x: frame.inset
                y: frame.inset
                width: Math.max(0, frame.width - 2 * x)
                height: Math.max(0, frame.height - y - 0.5)
                radius: Math.max(0, frame.radius - x)
                topRightRadius: Math.max(0, frame.rightRadius - x)
                bottomRightRadius: topRightRadius
            }
        }
        // Meet at the corner diagonals, leaving the bottom stroke on its own along the base.
        Edge {
            strokeColor: frame.stroke
            Corner { bottom: true; startAngle: 135; sweepAngle: 45; moveToStart: true }
            Corner { startAngle: 180; sweepAngle: 90 }
            Corner { right: true; startAngle: 270; sweepAngle: 90 }
            Corner { right: true; bottom: true; startAngle: 0; sweepAngle: 45 }
        }
        Edge {
            strokeColor: frame.editing ? Theme.controlBorderFocus : Theme.borderStrong
            startY: frame.height - 0.5
            Corner { bottom: true; startAngle: 135; sweepAngle: -45; moveToStart: true }
            PathLine { x: frame.width - frame.rightRadius; y: frame.height - 0.5 }
            Corner { right: true; bottom: true; startAngle: 90; sweepAngle: -45 }
        }
    }
}
