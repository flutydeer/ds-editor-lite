pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Tracks
import DsEditor.Controls

Item {
    id: preview
    required property ListView rows
    required property TrackListModel tracks
    property point dragPreviewOrigin
    property var dragPreview
    // Headless window systems may activate every new window, including tooltips.
    readonly property bool dragPreviewUsesWindow: Qt.platform.pluginName !== "minimal"
                                                 && Qt.platform.pluginName !== "offscreen"
    readonly property bool dragPreviewReady: !!dragPreview?.image && tracks.dragRow === dragPreview.row

    function updateMousePreview(row, globalOrigin) {
        dragPreviewOrigin = globalOrigin
        if (row < 0) {
            dragPreview = null
            return
        }
        if (dragPreview?.row === row)
            return
        const delegate = rows.itemAtIndex(row)
        if (!delegate)
            return
        const request = { row: row, width: delegate.width, height: delegate.height, image: null }
        dragPreview = request
        delegate.grabToImage(result => {
            if (dragPreview === request && tracks.dragRow === row)
                dragPreview = { row: row, width: request.width, height: request.height, image: result }
        })
    }
    component DragImage: Rectangle {
        // Composite the row with its backdrop before fading the preview as a whole.
        layer.enabled: visible
        opacity: 0.65
        color: Qt.tint(Theme.surfaceWindow, Theme.surfacePanel)
        Image {
            anchors.fill: parent
            source: preview.dragPreview?.image?.url ?? ""
            cache: false
        }
    }
    DragImage {
        objectName: "trackDragPreviewItem"
        readonly property point localOrigin: preview.mapFromGlobal(preview.dragPreviewOrigin)
        visible: !preview.dragPreviewUsesWindow && preview.dragPreviewReady
        x: localOrigin.x
        y: localOrigin.y
        width: preview.dragPreview?.width ?? 1
        height: preview.dragPreview?.height ?? 1
    }
    Window {
        objectName: "trackDragPreview"
        flags: Qt.ToolTip | Qt.FramelessWindowHint | Qt.WindowTransparentForInput
               | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
        transientParent: preview.Window.window
        visible: preview.dragPreviewUsesWindow && preview.dragPreviewReady
        x: Math.round(preview.dragPreviewOrigin.x)
        y: Math.round(preview.dragPreviewOrigin.y)
        width: Math.round(preview.dragPreview?.width ?? 1)
        height: Math.round(preview.dragPreview?.height ?? 1)
        color: "transparent"
        DragImage {
            anchors.fill: parent
        }
    }
}
