pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: pane
    anchors.fill: parent
    required property int axisWidth
    required property int toolbarHeight
    required property QtObject controller
    Component.onCompleted: controller.attachPanes(axis, canvas, toolbar)

    Item {
        id: toolbar
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: Math.min(pane.toolbarHeight, pane.height)
    }
    Item {
        id: axis
        anchors { top: toolbar.bottom; left: parent.left; bottom: parent.bottom }
        width: Math.min(pane.axisWidth, pane.width)
    }
    Item {
        id: canvas
        anchors { top: toolbar.bottom; left: axis.right; right: parent.right; bottom: parent.bottom }
    }
}
