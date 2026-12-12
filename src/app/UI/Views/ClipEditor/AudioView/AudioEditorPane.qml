import QtQuick
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: pane
    anchors.fill: parent
    required property int axisWidth
    required property int rulerHeight
    required property QtObject controller
    readonly property bool hasClip: controller.hasClip

    Component.onCompleted: controller.registerPanes(timeline, axis, canvas)

    Rectangle {
        id: corner
        width: Math.min(pane.axisWidth, pane.width)
        height: Math.min(pane.rulerHeight, pane.height)
        color: Theme.surfacePanel
        visible: pane.hasClip
    }
    Item {
        id: timeline
        anchors { top: parent.top; left: corner.right; right: parent.right }
        height: corner.height
        visible: pane.hasClip
    }
    Item {
        id: axis
        anchors { top: corner.bottom; left: parent.left; bottom: parent.bottom }
        width: corner.width
        visible: pane.hasClip
    }
    Item {
        id: canvas
        anchors { top: timeline.bottom; left: axis.right; right: parent.right; bottom: parent.bottom }
        visible: pane.hasClip
    }
    ScreenLabel {
        anchors.fill: parent
        visible: !pane.hasClip
        text: qsTranslate("AudioView", "Select a clip to edit")
        font: ScreenControlStyle.controlFont
        color: Theme.controlForegroundDisabled
        horizontalAlignment: Qt.AlignHCenter
        originRoot: pane.Window.window ? pane.Window.window.contentItem : pane
        rootOrigin: Qt.point(0, 0)
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
}
