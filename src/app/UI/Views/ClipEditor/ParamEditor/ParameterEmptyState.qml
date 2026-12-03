pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry

FocusScope {
    id: notice
    objectName: "speakerMixEmptyState"
    anchors.fill: parent
    visible: false
    z: 100
    clip: true
    required property var colors
    required property font controlFont
    property point renderOrigin
    property bool externalScene
    readonly property point windowOrigin: externalScene
        ? Geometry.screenOrigin(notice, null, renderOrigin) : renderOrigin
    property string title
    property string message
    property string actionLabel
    readonly property bool compact: height < 180
    readonly property bool minimal: height < 120
    property color speakerFill: "transparent"
    readonly property color textSurface: Qt.tint(Qt.tint(colors["editor.canvas"], speakerFill),
                                                 colors["speakerMix.emptyState.fill"])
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

        ScreenLabel {
            width: parent.width
            visible: text.length > 0
            text: notice.title
            font: notice.controlFont
            horizontalAlignment: Qt.AlignHCenter
            translucentSurface: true
            backgroundColor: notice.textSurface
            originRoot: notice
            rootOrigin: notice.windowOrigin
            color: notice.colors["speakerMix.emptyState.text"]
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        ScreenLabel {
            width: parent.width
            text: notice.message
            font: notice.controlFont
            horizontalAlignment: Qt.AlignHCenter
            wrap: !notice.compact
            translucentSurface: true
            backgroundColor: notice.textSurface
            originRoot: notice
            rootOrigin: notice.windowOrigin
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
            originRoot: notice
            rootOrigin: notice.windowOrigin
            underlyingColor: notice.textSurface
            font: notice.controlFont
            onClicked: notice.actionRequested()
        }
    }
}
