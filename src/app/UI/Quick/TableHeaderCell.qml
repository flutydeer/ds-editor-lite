pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

ControlSurface {
    id: cell
    required property string display
    property bool divider: true
    property color hoverFill: Qt.tint(Theme.surfaceRaised, Theme.controlFillHover)
    implicitHeight: ControlStyle.tableHeaderHeight()
    radius: 0
    alignFill: true
    fill: hover.hovered ? hoverFill : Theme.surfaceRaised
    Accessible.role: Accessible.ColumnHeader
    Accessible.name: display
    HoverHandler { id: hover }
    ThemedLabel {
        anchors.fill: parent
        anchors.leftMargin: ControlStyle.tableHeaderPadding()
        anchors.rightMargin: ControlStyle.tableHeaderPadding() + separator.width
        font: ControlStyle.controlFont
        text: cell.display
    }
    PixelAlignedRect {
        id: separator
        edge: Qt.RightEdge
        anchors.right: parent.right
        width: ControlStyle.tableHeaderDividerWidth()
        height: parent.height
        visible: cell.divider
        color: Theme.borderSubtle
    }
}
