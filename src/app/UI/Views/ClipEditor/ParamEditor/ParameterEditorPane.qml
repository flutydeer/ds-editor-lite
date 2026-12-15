pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Controls

Item {
    id: pane
    anchors.fill: parent
    required property int axisWidth
    required property int toolbarHeight
    required property QtObject controller
    Component.onCompleted: controller.attachPanes(canvas, toolbar)

    Item {
        id: toolbar
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: Math.min(pane.toolbarHeight, pane.height)
    }
    Rectangle {
        id: axis
        color: Theme.surfacePanel
        bottomLeftRadius: 6
        clip: true
        component ValueLabel: ThemedLabel {
            anchors.right: parent.right
            anchors.rightMargin: 4
            width: Math.max(0, parent.width - 8)
            horizontalAlignment: Text.AlignRight
            font: ControlStyle.controlFont
            color: Theme.controlForegroundDisabled
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        ValueLabel {
            anchors.top: parent.top
            text: pane.controller.upperValue
        }
        ValueLabel {
            anchors.bottom: parent.bottom
            text: pane.controller.lowerValue
        }
        anchors { top: toolbar.bottom; left: parent.left; bottom: parent.bottom }
        width: Math.min(pane.axisWidth, pane.width)
    }
    Item {
        id: canvas
        anchors { top: toolbar.bottom; left: axis.right; right: parent.right; bottom: parent.bottom }
    }
}
