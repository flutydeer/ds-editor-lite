import QtQuick
import DsEditor.Controls
import DsEditor.Theme

Rectangle {
    id: panel
    anchors.fill: parent
    clip: true
    radius: 6
    required property QtObject controller
    color: Theme.surfacePanel
    Component.onCompleted: controller.attachPanes(header, page)

    Rectangle {
        anchors.fill: parent
        radius: panel.radius
        color: "transparent"
        border.color: panel.controller.active ? Theme.borderStrong : Theme.borderSubtle
        border.width: 1
    }
    Item {
        id: header
        x: 1
        width: Math.max(0, panel.width - 2)
        height: Math.min(panel.height, panel.controller.headerHeight)
    }
    PixelAlignedRect {
        edge: Qt.BottomEdge
        anchors { bottom: header.bottom; left: header.left; right: header.right }
        height: 1
        color: Theme.borderSubtle
    }
    Item {
        id: page
        anchors { top: header.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
        clip: true
    }
}
