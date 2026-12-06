pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry

Item {
    id: shell
    required property bool nativeFrame
    property bool showCloseButton: true
    property bool trafficLights: Qt.platform.os === "osx"
    required property bool windowActive
    property string captionText: shell.Window.window?.title ?? ""
    property point windowOrigin: Qt.point(0, 0)
    property font captionFont
    property color captionInk: "transparent"
    property color surface: "transparent"
    property color divider: "transparent"
    property real animationScale: 1
    readonly property alias titleBar: titleBar
    readonly property alias trafficArea: trafficArea
    readonly property alias closeButton: closeButton
    readonly property alias bodyPane: bodyPane
    signal closeRequested()
    property bool appearanceReady: false
    function updateOpacity(animate: bool) {
        if (!appearanceReady)
            return
        fade.stop()
        const target = windowActive ? 1 : 0.5
        if (!animate || animationScale <= 0) {
            titleBar.opacity = target
        } else if (titleBar.opacity !== target) {
            fade.from = titleBar.opacity
            fade.to = target
            fade.duration = (windowActive ? 100 : 300) * animationScale
            fade.start()
        }
    }
    onWindowActiveChanged: updateOpacity(true)
    onAnimationScaleChanged: updateOpacity(true)
    Component.onCompleted: {
        appearanceReady = true
        updateOpacity(false)
    }

    Item {
        id: titleBar
        objectName: "DialogTitleBar"
        visible: !shell.nativeFrame
        width: parent.width
        height: visible ? 32 : 0
        NumberAnimation {
            id: fade
            target: titleBar
            property: "opacity"
            easing.type: Easing.OutCubic
        }
        Item {
            id: trafficArea
            width: shell.trafficLights ? 74 : 16
            height: parent.height
        }
        WindowCaption {
            id: caption
            objectName: "DialogTitleBarLabel"
            anchors.left: trafficArea.right
            anchors.right: closeButton.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            leadingInset: 0
            trailingInset: 0
            elide: Qt.ElideNone
            title: shell.captionText
            titleFont: shell.captionFont
            ink: shell.captionInk
            surface: shell.surface
            windowOrigin: Geometry.screenOrigin(caption, shell, shell.windowOrigin)
        }
        SystemWindowButton {
            id: closeButton
            objectName: "CloseButton"
            visible: !shell.trafficLights && shell.showCloseButton
            anchors.right: parent.right
            width: visible ? 48 : 0
            height: parent.height
            closeControl: true
            enterDuration: 100 * shell.animationScale
            leaveDuration: 300 * shell.animationScale
            windowOrigin: Geometry.screenOrigin(closeButton, shell, shell.windowOrigin)
            onActivated: shell.closeRequested()
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: shell.divider
        }
    }
    Item {
        id: bodyPane
        anchors.top: titleBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        FocusDismissal {}
    }
}
