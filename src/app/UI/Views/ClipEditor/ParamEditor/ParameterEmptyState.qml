pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

FocusScope {
    id: notice
    objectName: "speakerMixEmptyState"
    anchors.fill: parent
    visible: false
    z: 100
    clip: true
    readonly property font controlFont: ControlStyle.controlFont
    required property QtObject controller
    readonly property string title: controller.noticeTitle
    readonly property string message: controller.noticeMessage
    readonly property string actionLabel: controller.noticeAction
    readonly property bool compact: height < 180
    readonly property bool minimal: height < 120
    readonly property real contentWidth: Math.max(1, Math.min(840, width - 2 * (minimal ? 12 : compact ? 24 : 48)))
    Accessible.role: Accessible.Pane
    Accessible.name: title || message
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Delete || event.key === Qt.Key_Escape)
            event.accepted = true
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.speakerMixEmptyStateFill
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: notice.forceActiveFocus(Qt.MouseFocusReason)
        onWheel: wheel => wheel.accepted = true
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.ceil((notice.height - height) / 2)
        width: notice.contentWidth
        spacing: notice.minimal ? 4 : notice.compact ? 6 : 8

        ThemedLabel {
            width: parent.width
            visible: text.length > 0
            text: notice.title
            font: notice.controlFont
            horizontalAlignment: Qt.AlignHCenter
            color: Theme.speakerMixEmptyStateText
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        ThemedLabel {
            width: parent.width
            text: notice.message
            font: notice.controlFont
            horizontalAlignment: Qt.AlignHCenter
            wrapMode: !notice.compact ? Text.WordWrap : Text.NoWrap
            color: Theme.speakerMixEmptyStateText
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        ParameterTextButton {
            objectName: "parameterEmptyStateAction"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: text.length > 0
            focus: visible
            text: notice.actionLabel
            font: notice.controlFont
            onClicked: notice.controller.onEmptyStateAction()
        }
    }
}
