import QtQuick

Rectangle {
    id: panel
    anchors.fill: parent
    clip: true
    radius: 6
    property int headerHeight
    property color dividerColor
    property color outlineColor
    readonly property alias headerSlot: header
    readonly property alias pageSlot: page

    Rectangle {
        anchors.fill: parent
        radius: panel.radius
        color: "transparent"
        border.color: panel.outlineColor
        border.width: 1
    }
    Item {
        id: header
        x: 1
        width: Math.max(0, panel.width - 2)
        height: Math.min(panel.height, panel.headerHeight)
    }
    Rectangle {
        anchors { bottom: header.bottom; left: header.left; right: header.right }
        height: 1
        color: panel.dividerColor
    }
    Item {
        id: page
        anchors { top: header.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
        clip: true
    }
}
