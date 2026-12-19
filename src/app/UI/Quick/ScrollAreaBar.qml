pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.ScrollBar {
    id: bar
    required property Item viewport
    property Item headerItem: null
    property bool needed: size < 1
    readonly property int extent: UiMetrics.scrollbarExtent
    readonly property int gutter: needed ? extent : 0
    parent: viewport.parent
    x: horizontal ? viewport.x : viewport.x + viewport.width
    y: horizontal ? viewport.y + viewport.height : headerItem ? headerItem.y : viewport.y
    width: horizontal ? viewport.width : extent
    height: horizontal ? extent : viewport.y + viewport.height - y
    visible: needed && viewport.visible
    hoverEnabled: true
    padding: 0
    background: null
    contentItem: Item {
        HoverHandler { id: handleHover }
        Rectangle {
            readonly property int inset: handleHover.hovered || bar.pressed ? 5 : 6
            anchors.centerIn: parent
            width: Math.max(0, parent.width - 2 * inset)
            height: Math.max(0, parent.height - 2 * inset)
            radius: bar.extent / 2 - inset
            visible: bar.enabled && bar.size < 1
            color: bar.pressed ? Theme.scrollbarHandlePressed
                              : handleHover.hovered ? Theme.scrollbarHandleHover : Theme.scrollbarHandle
        }
    }
}
