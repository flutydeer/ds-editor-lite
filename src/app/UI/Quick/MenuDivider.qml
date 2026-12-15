pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Theme

Basic.MenuSeparator {
    id: divider
    property bool indented: false
    leftPadding: indented ? 34 : horizontalPadding
    rightPadding: indented ? 0 : horizontalPadding
    verticalPadding: (ControlStyle.menuSeparatorHeight() - implicitContentHeight) / 2
    contentItem: PixelAlignedRect {
        edge: Qt.TopEdge
        implicitHeight: 1
        color: divider.indented ? Theme.controlFillDisabled : Theme.borderSubtle
    }
    background: null
}
