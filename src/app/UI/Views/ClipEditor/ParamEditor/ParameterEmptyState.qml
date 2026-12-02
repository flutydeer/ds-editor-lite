pragma ComponentBehavior: Bound
import QtQuick

FocusScope {
    id: notice
    objectName: "speakerMixEmptyState"
    anchors.fill: parent
    visible: false
    z: 100
    clip: true
    required property var colors
    required property font controlFont
    property string title
    property string message
    property string actionLabel
    readonly property bool compact: height < 180
    readonly property bool minimal: height < 120
    readonly property real contentWidth: Math.max(1, Math.min(840, width - 2 * (minimal ? 12 : compact ? 24 : 48)))
    signal actionRequested()
    Accessible.role: Accessible.Pane
    Accessible.name: title || message
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Delete || event.key === Qt.Key_Escape)
            event.accepted = true
    }

    Rectangle {
        anchors.fill: parent
        color: notice.colors["speakerMix.emptyState.fill"]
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

        Text {
            width: parent.width
            visible: text.length > 0
            text: notice.title
            font: notice.controlFont
            renderType: Text.NativeRendering
            horizontalAlignment: Text.AlignHCenter
            color: notice.colors["speakerMix.emptyState.text"]
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        Text {
            width: parent.width
            text: notice.message
            font: notice.controlFont
            renderType: Text.NativeRendering
            horizontalAlignment: Text.AlignHCenter
            wrapMode: notice.compact ? Text.NoWrap : Text.WordWrap
            elide: notice.compact ? Text.ElideRight : Text.ElideNone
            color: notice.colors["speakerMix.emptyState.text"]
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        ParameterTextButton {
            objectName: "parameterEmptyStateAction"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: text.length > 0
            focus: visible
            text: notice.actionLabel
            colors: notice.colors
            font: notice.controlFont
            onClicked: notice.actionRequested()
        }
    }
}
