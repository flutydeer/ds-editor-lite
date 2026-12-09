pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: surface
    required property QtObject appearance
    required property QtObject taskModel
    readonly property var colors: appearance.colors
    readonly property int footerMargin: 16
    readonly property int rowWidthHint: taskModel.preferredRowWidth

    FocusDismissal {}

    ScreenControlShape {
        anchors.fill: parent
        anchors.bottomMargin: surface.footerMargin
        originRoot: surface
        rootOrigin: Qt.point(0, 0)
        fill: "transparent"
        radius: 0
        strokeEdges: Qt.TopEdge | Qt.RightEdge
        stroke: surface.colors["border.subtle"]
    }

    ListView {
        id: list
        objectName: "taskList"
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.rightMargin: 1 + vertical.gutter
        anchors.bottomMargin: surface.footerMargin + horizontal.gutter
        clip: true
        model: surface.taskModel
        currentIndex: -1
        keyNavigationEnabled: true
        activeFocusOnTab: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalAndVerticalFlick
        contentWidth: count ? Math.max(width, surface.rowWidthHint) : width
        Accessible.role: Accessible.List

        Basic.ScrollBar.vertical: ScrollAreaBar {
            id: vertical
            viewport: list
            colors: surface.colors
            needed: list.contentHeight > surface.height - list.anchors.topMargin - surface.footerMargin
                    - (surface.rowWidthHint > surface.width - 1 ? horizontal.extent : 0)
        }
        Basic.ScrollBar.horizontal: ScrollAreaBar {
            id: horizontal
            viewport: list
            colors: surface.colors
            needed: list.contentWidth > list.width
        }

        delegate: Basic.ItemDelegate {
            id: row
            required property int index
            required property string taskTitle
            required property string taskMessage
            required property point taskRange
            required property int taskProgress
            required property bool taskBusy
            required property int runningStatus
            readonly property color rowTint: highlighted ? surface.colors["selection.fill"]
                                             : hovered ? surface.colors["control.fill.hover"]
                                                       : "transparent"
            readonly property color rowColor: Qt.tint(surface.colors["surface.window"], rowTint)
            objectName: "taskRow"
            width: list.contentWidth
            height: 72
            topPadding: 12
            leftPadding: 17
            rightPadding: 17
            bottomPadding: 0
            hoverEnabled: true
            highlighted: ListView.isCurrentItem
            Accessible.role: Accessible.ListItem
            Accessible.name: taskTitle
            Accessible.description: taskMessage
            onClicked: {
                list.currentIndex = index
                list.forceActiveFocus(Qt.MouseFocusReason)
            }

            background: ScreenControlShape {
                originRoot: surface
                rootOrigin: Qt.point(0, 0)
                radius: 6
                fill: row.rowTint
            }

            contentItem: Column {
                spacing: 5
                ScreenLabel {
                    objectName: "taskTitle"
                    width: parent.width
                    height: implicitHeight
                    text: row.taskTitle
                    font: surface.appearance.controlFont
                    color: surface.colors["text.primary"]
                    backgroundColor: row.rowColor
                    originRoot: surface
                    rootOrigin: Qt.point(0, 0)
                }
                TaskProgressBar {
                    objectName: "taskRowProgress"
                    width: parent.width
                    height: implicitHeight
                    appearance: surface.appearance
                    originRoot: surface
                    range: row.taskRange
                    progressValue: row.taskProgress
                    indeterminate: row.taskBusy
                    taskStatus: row.runningStatus
                    Accessible.name: row.taskTitle
                }
                ScreenLabel {
                    objectName: "taskMessage"
                    width: parent.width
                    height: implicitHeight
                    text: row.taskMessage
                    font: surface.appearance.controlFont
                    color: surface.colors["text.primary"]
                    backgroundColor: row.rowColor
                    originRoot: surface
                    rootOrigin: Qt.point(0, 0)
                }
            }
        }
    }
}
