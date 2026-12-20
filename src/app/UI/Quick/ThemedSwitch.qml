pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import QtQuick.Shapes
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Switch {
    id: button
    required property real animationScale
    implicitWidth: 40
    implicitHeight: UiMetrics.controlHeight
    padding: 0
    hoverEnabled: true
    indicator: Item {
        id: indicator
        width: button.implicitWidth
        height: button.implicitHeight
        property real position: button.visualPosition
        property real thumbScale: button.pressed ? 0.85 : button.hovered && button.enabled ? 1.25 : 1
        // Only the thumb travels past its endpoint during the spring animation.
        function blend(off: color, on: color): color {
            const t = Math.max(0, Math.min(1, position))
            return Qt.rgba(off.r + t * (on.r - off.r), off.g + t * (on.g - off.g),
                           off.b + t * (on.b - off.b), off.a + t * (on.a - off.a))
        }
        Behavior on position {
            enabled: button.animationScale > 0
            NumberAnimation { duration: Math.round(400 * button.animationScale); easing.type: Easing.OutBack }
        }
        Behavior on thumbScale {
            enabled: button.animationScale > 0
            NumberAnimation { duration: Math.round(200 * button.animationScale); easing.type: Easing.OutCubic }
        }
        Rectangle {
            id: track
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: parent.height - 8
            radius: height / 2
            color: button.enabled
                ? indicator.blend(Theme.switchTrackOff, Theme.switchTrackOn)
                : indicator.blend(Theme.switchTrackOffDisabled, Theme.switchTrackOnDisabled)
            // Move and scale one circle without rebuilding its path on every animation frame.
            Shape {
                width: track.height
                height: width
                x: (track.width - width) * indicator.position
                scale: indicator.thumbScale
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: -1
                    fillColor: button.enabled
                        ? indicator.blend(Theme.switchThumbOff, Theme.switchThumbOn)
                        : indicator.blend(Theme.switchThumbOffDisabled, Theme.switchThumbOnDisabled)
                    PathAngleArc {
                        centerX: track.radius
                        centerY: track.radius
                        radiusX: track.radius / 2
                        radiusY: radiusX
                        sweepAngle: 360
                    }
                }
            }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: 2
            color: "transparent"; border.width: 1; radius: UiMetrics.itemRadius
            border.color: Theme.controlBorderFocus
            visible: button.visualFocus
        }
    }
    contentItem: null
    background: null
}
