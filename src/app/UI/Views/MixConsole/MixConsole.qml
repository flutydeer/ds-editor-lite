pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import DsEditor.Mixer

Item {
    id: root
    anchors.fill: parent
    anchors.topMargin: 1
    required property MixConsoleModel channels
    readonly property font controlFont: ControlStyle.controlFont
    readonly property int channelWidth: 97
    implicitWidth: 388
    implicitHeight: 318
    clip: true

    function stopScrolling() { wheel.stop(); strips.cancelFlick() }
    ScrollableViewport { id: wheel; viewport: strips; horizontalOnly: true }
    Rectangle { anchors.fill: parent; color: Theme.surfacePanel }
    ListView {
        id: strips
        objectName: "channelListView"
        x: 0; y: 0
        width: Math.max(0, root.width - root.channelWidth)
        height: Math.max(0, root.height - scrollbar.height)
        model: root.channels
        orientation: ListView.Horizontal
        property bool updatingBar: false
        clip: true
        keyNavigationEnabled: true
        activeFocusOnTab: true
        onContentXChanged: {
            syncBar()
            root.channels.repositionEditor()
        }
        onContentWidthChanged: syncBar()
        onWidthChanged: syncBar()
        function syncBar() {
            updatingBar = true
            scrollbar.setMetrics(Math.max(0, Math.round(contentWidth - width)),
                                 Math.max(1, Math.round(width)), root.channelWidth, Math.round(contentX))
            updatingBar = false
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
        height: strips.height
        channel: root.channels.master
        number: 0
        sceneRoot: root
    }
    EditorScrollBar {
        id: scrollbar
        objectName: "mixerScrollBar"
        orientation: Qt.Horizontal
        persistent: true
        handleFill: Theme.scrollbarHandle
        handleHover: Theme.scrollbarHandleHover
        handlePressed: Theme.scrollbarHandlePressed
        x: 0; y: strips.height
        width: strips.width; height: UiMetrics.scrollbarExtent
        enabled: maximumValue > 0
        onInteractionStarted: root.stopScrolling()
        onValueChanged: if (!strips.updatingBar && Math.abs(strips.contentX - value) > 0.5)
            strips.contentX = value
    }
    Component.onCompleted: strips.syncBar()
}
