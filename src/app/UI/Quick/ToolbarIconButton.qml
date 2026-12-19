pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    required property string glyph
    property int side: UiMetrics.iconSize
    property color tint: !enabled ? Theme.iconDisabled : checked ? Theme.accentDefault : Theme.iconPrimary
    property color fill: down ? Theme.controlFillPressed
        : checked ? (hovered ? Theme.selectionHoverFill : Theme.selectionFill)
        : hovered ? Theme.controlFillHover : "transparent"
    property alias focusColor: surface.focusColor
    property alias underlay: surface.underlay
    property alias radius: surface.radius
    implicitWidth: UiMetrics.controlHeight
    implicitHeight: UiMetrics.controlHeight
    padding: 0
    horizontalPadding: 0
    hoverEnabled: true
    Accessible.name: text
    contentItem: EditorIcon {
        glyph: button.glyph
        side: button.side
        tint: button.tint
    }
    background: ControlSurface {
        id: surface
        radius: UiMetrics.itemRadius
        fill: button.fill
    }
}
