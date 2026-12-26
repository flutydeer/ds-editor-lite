pragma ComponentBehavior: Bound
import QtQuick

EditorScrollBar {
    id: bar
    required property Flickable viewport
    property Item geometryHost: viewport
    parent: geometryHost
    anchors.right: parent.right
    anchors.top: viewport.top
    anchors.bottom: viewport.bottom
    orientation: Qt.Vertical
    visible: maximumValue > 0 && viewport.visible
    enabled: viewport.enabled

    property bool updating: false
    function syncViewport() {
        updating = true
        setMetrics(Math.max(0, Math.round(viewport.contentHeight - viewport.height)),
                   Math.max(1, Math.round(viewport.height)), 20,
                   Math.round(viewport.contentY - viewport.originY))
        updating = false
    }
    Component.onCompleted: syncViewport()
    Connections {
        target: bar.viewport
        function onHeightChanged() { bar.syncViewport() }
        function onContentHeightChanged() { bar.syncViewport() }
        function onContentYChanged() { bar.syncViewport() }
        function onOriginYChanged() { bar.syncViewport() }
    }
    onInteractionStarted: viewport.cancelFlick()
    onValueChanged: {
        if (!updating && Math.abs(viewport.contentY - viewport.originY - value) > 0.5)
            viewport.contentY = viewport.originY + value
    }
    HoverHandler {
        parent: bar.viewport
        enabled: bar.visible
        onHoveredChanged: if (hovered) bar.showActivity()
        onPointChanged: if (hovered) bar.showActivity()
    }
}
