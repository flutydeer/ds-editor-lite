pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme

Item {
    id: preview
    required property QtObject reorder
    required property var rowLayout
    readonly property point globalOrigin: mapToGlobal(reorder.previewOrigin)
    // Headless window systems may activate every new window, including tooltips.
    readonly property bool dragPreviewUsesWindow: Qt.platform.pluginName !== "minimal"
                                                 && Qt.platform.pluginName !== "offscreen"
    readonly property bool dragPreviewReady: reorder.sourceRow >= 0 && reorder.previewUrl.toString() !== ""
    readonly property int previewHeight: dragPreviewReady ? rowLayout.height(reorder.sourceRow) : 1

    component DragImage: Rectangle {
        // Composite the row with its backdrop before fading the preview as a whole.
        layer.enabled: visible
        opacity: 0.65
        color: Qt.tint(Theme.surfaceWindow, Theme.surfacePanel)
        Image {
            anchors.fill: parent
            source: preview.reorder.previewUrl
            cache: false
        }
    }
    DragImage {
        objectName: "trackDragPreviewItem"
        visible: !preview.dragPreviewUsesWindow && preview.dragPreviewReady
        x: preview.reorder.previewOrigin.x
        y: preview.reorder.previewOrigin.y
        width: preview.width
        height: preview.previewHeight
    }
    Window {
        objectName: "trackDragPreview"
        flags: Qt.ToolTip | Qt.FramelessWindowHint | Qt.WindowTransparentForInput
               | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
        transientParent: preview.Window.window
        visible: preview.dragPreviewUsesWindow && preview.dragPreviewReady
        x: Math.round(preview.globalOrigin.x)
        y: Math.round(preview.globalOrigin.y)
        width: Math.round(preview.width)
        height: Math.round(preview.previewHeight)
        color: "transparent"
        DragImage {
            anchors.fill: parent
        }
    }
}
