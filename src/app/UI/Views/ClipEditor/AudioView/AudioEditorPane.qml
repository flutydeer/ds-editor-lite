import QtQuick

Item {
    id: pane
    anchors.fill: parent
    required property int axisWidth
    required property int rulerHeight
    property color panelColor
    property color hintColor
    property font hintFont
    property string hintText
    property point sceneOrigin
    property bool hasClip
    readonly property alias timelineSlot: timeline
    readonly property alias axisSlot: axis
    readonly property alias canvasSlot: canvas

    Rectangle {
        id: corner
        width: Math.min(pane.axisWidth, pane.width)
        height: Math.min(pane.rulerHeight, pane.height)
        color: pane.panelColor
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
        text: pane.hintText
        font: pane.hintFont
        color: pane.hintColor
        horizontalAlignment: Qt.AlignHCenter
        originRoot: pane.Window.window ? pane.Window.window.contentItem : pane
        rootOrigin: pane.sceneOrigin
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
}
