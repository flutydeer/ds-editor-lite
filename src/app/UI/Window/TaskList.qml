pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

ScreenRoot {
    id: surface
    required property QtObject appearance
    required property QtObject taskModel
    readonly property int footerMargin: 16
    readonly property int rowWidthHint: taskModel.preferredRowWidth

    FocusDismissal {}

    PixelAlignedRect {
        edge: Qt.TopEdge
        width: parent.width
        height: 1
        color: Theme.borderSubtle
    }
    PixelAlignedRect {
        edge: Qt.RightEdge
        anchors.right: parent.right
        width: 1
        height: parent.height - surface.footerMargin
        color: Theme.borderSubtle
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
            needed: list.contentHeight > surface.height - list.anchors.topMargin - surface.footerMargin
                    - (surface.rowWidthHint > surface.width - 1 ? horizontal.extent : 0)
        }
        Basic.ScrollBar.horizontal: ScrollAreaBar {
            id: horizontal
            viewport: list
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
            readonly property color rowTint: highlighted ? Theme.selectionFill
                                             : hovered ? Theme.controlFillHover
                                                       : "transparent"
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

            background: ControlSurface {
                radius: UiMetrics.itemRadius
                fill: row.rowTint
            }

            contentItem: Column {
                spacing: 5
                ThemedLabel {
                    objectName: "taskTitle"
                    width: parent.width
                    height: implicitHeight
                    text: row.taskTitle
                    font: surface.appearance.controlFont
                    color: Theme.textPrimary
                }
                TaskProgressBar {
                    objectName: "taskRowProgress"
                    width: parent.width
                    height: implicitHeight
                    motionDuration: surface.appearance.motionDuration
                    presented: surface.appearance.presented
                    range: row.taskRange
                    progressValue: row.taskProgress
                    indeterminate: row.taskBusy
                    taskStatus: row.runningStatus
                    Accessible.name: row.taskTitle
                }
                ThemedLabel {
                    objectName: "taskMessage"
                    width: parent.width
                    height: implicitHeight
                    text: row.taskMessage
                    font: surface.appearance.controlFont
                    color: Theme.textPrimary
                }
            }
        }
    }
}
