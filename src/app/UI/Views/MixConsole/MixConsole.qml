pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Mixer
import "ScreenGeometry.js" as Geometry

Item {
    id: root
    anchors.fill: parent
    anchors.margins: contentInset
    required property MixConsoleModel channels
    required property font controlFont
    required property var colors
    property int contentInset: 1
    readonly property point windowOrigin: Geometry.screenOrigin(root, null, Qt.point(0, 0))
    readonly property int channelWidth: 97
    implicitWidth: 388
    implicitHeight: 318
    clip: true

    function stopScrolling() { wheel.stop(); strips.cancelFlick() }
    MixerWheelInput { id: wheel; viewport: strips }
    Rectangle { anchors.fill: parent; color: root.colors["surface.panel"] }
    ListView {
        id: strips
        objectName: "channelListView"
        x: 0; y: 0
        width: Math.max(0, root.width - root.channelWidth)
        height: root.height
        model: root.channels
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        keyNavigationEnabled: true
        activeFocusOnTab: true
        onMovementStarted: wheel.stop()
        onContentXChanged: {
            syncBar()
            root.channels.repositionEditor()
        }
        onContentWidthChanged: Qt.callLater(syncBar)
        onWidthChanged: Qt.callLater(syncBar)
        function syncBar() {
            scrollbar.setMetrics(Math.max(0, Math.round(contentWidth - width)),
                                 Math.max(1, Math.round(width)), root.channelWidth, Math.round(contentX))
        }
        delegate: MixerStrip {
            required property int index
            objectName: "mixChannel"
            sceneRoot: root
            number: index + 1
            width: root.channelWidth
            height: strips.height
        }
    }
    MixerStrip {
        id: master
        objectName: "masterChannel"
        x: strips.width; y: 0
        width: root.channelWidth
        height: root.height
        channel: root.channels.master
        number: 0
        sceneRoot: root
    }
    EditorScrollBar {
        id: scrollbar
        objectName: "mixerScrollBar"
        orientation: Qt.Horizontal
        menuColors: root.colors
        anchors.left: strips.left
        anchors.right: strips.right
        anchors.bottom: strips.bottom
        height: 16
        visible: maximumValue > 0
        readonly property point origin: Geometry.screenOrigin(scrollbar, root, root.windowOrigin)
        readonly property point snap: Geometry.snapOffset(origin, root.windowOrigin, Screen.devicePixelRatio)
        pixelOffset: Geometry.paintOffset(root.windowOrigin, snap, Screen.devicePixelRatio)
        onInteractionStarted: root.stopScrolling()
        onValueChanged: { if (Math.abs(strips.contentX - value) > 0.5) strips.contentX = value }
        HoverHandler {
            parent: strips
            enabled: scrollbar.visible
            onHoveredChanged: if (hovered) scrollbar.showActivity()
            onPointChanged: if (hovered) scrollbar.showActivity()
        }
    }
    Component.onCompleted: Qt.callLater(strips.syncBar)
}
