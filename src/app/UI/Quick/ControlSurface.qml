pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import DsEditor.Controls

Rectangle {
    id: surface
    property color fill: "transparent"
    property color underlay: "transparent"
    property color stroke: "transparent"
    property color focusColor: "transparent"
    // Also snap a borderless fill when it shares an edge with a divider.
    property bool alignFill: false

    radius: UiMetrics.fieldRadius
    readonly property color outline: focusColor.a ? focusColor : stroke
    readonly property color surfaceColor: {
        if (!underlay.a || fill.a === 1)
            return fill
        // State and base can both be translucent. Weight their contributions
        // by coverage before drawing a single antialiased outline.
        const base = underlay.a * (1 - fill.a)
        const alpha = fill.a + base
        return Qt.rgba((fill.r * fill.a + underlay.r * base) / alpha,
                       (fill.g * fill.a + underlay.g * base) / alpha,
                       (fill.b * fill.a + underlay.b * base) / alpha, alpha)
    }
    color: decoration.active ? "transparent" : surfaceColor

    // Rectangle removes the entire border from its fill. A centered stroke
    // overlaps half the fill, retaining the inner highlight of translucent edges.
    Loader {
        id: decoration
        anchors.fill: parent
        active: surface.outline.a > 0 || surface.alignFill
        sourceComponent: PixelAlignedFrame {
            id: frame
            readonly property real lineWidth: surface.outline.a ? 1 : 0

            Shape {
                id: shape
                x: frame.pixelBounds.x
                y: frame.pixelBounds.y
                width: frame.pixelBounds.width
                height: frame.pixelBounds.height
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: surface.outline
                    strokeWidth: frame.lineWidth || -1
                    joinStyle: ShapePath.RoundJoin
                    fillColor: surface.surfaceColor
                    PathRectangle {
                        function innerRadius(outer: real): real {
                            return Math.max(0, outer - strokeAdjustment / 2)
                        }
                        width: shape.width
                        height: shape.height
                        topLeftRadius: innerRadius(surface.topLeftRadius)
                        topRightRadius: innerRadius(surface.topRightRadius)
                        bottomLeftRadius: innerRadius(surface.bottomLeftRadius)
                        bottomRightRadius: innerRadius(surface.bottomRightRadius)
                        strokeAdjustment: frame.lineWidth
                    }
                }
            }
        }
    }
}
