pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import DsEditor.Theme
import DsEditor.Controls
import "qrc:/ui/Viewport.js" as Viewport

ScreenRoot {
    id: workspace

    required property QtObject host
    readonly property alias divider: divider
    readonly property int titleHeight: host.titleHeight
    readonly property real viewportWidth: edge(width)
    readonly property real inset: edge(host.panelInset)
    readonly property real dividerHeight: edge(host.dividerHeight)
    Component.onCompleted: host.attachPanes(titlePane, trackPane, editorPane)

    // Place the entire bar or panel on the same pixel boundaries as its outline.
    // Its controls can then keep their relative positions as the window resizes.
    function edge(value: real): real {
        return Viewport.aligned(value, Screen.devicePixelRatio)
    }

    property real trackHeightAfterDrag: -1
    property bool tracksShown: true
    property bool editorShown: true

    readonly property bool hasTracks: !!host.tracks
    readonly property bool hasEditor: !!host.editor
    readonly property bool split: workspace.hasTracks && workspace.hasEditor
    readonly property real available: Math.max(0, edge(height) - titlePane.height - inset
                                               - (split ? dividerHeight : 0))
    readonly property real minimumTop: Math.min(edge(host.minimumTrackHeight),
                                               Math.max(0, available - edge(host.minimumEditorHeight)))
    readonly property real maximumTop: Math.max(minimumTop, available - edge(host.minimumEditorHeight))
    readonly property real topExtent: !workspace.hasTracks || !tracksShown ? 0
        : !workspace.hasEditor || !editorShown ? available
        : Math.min(maximumTop, Math.max(minimumTop,
                   edge(trackHeightAfterDrag < 0 ? host.preferredTrackHeight : trackHeightAfterDrag)))
    readonly property real bottomExtent: workspace.hasEditor && editorShown ? available - topExtent : 0

    Connections {
        target: workspace.host
        function onPanelVisibilityRequested(tracks: bool, editor: bool) {
            if (workspace.split && workspace.tracksShown && workspace.editorShown && (!tracks || !editor))
                workspace.trackHeightAfterDrag = workspace.topExtent
            workspace.tracksShown = tracks
            workspace.editorShown = editor
        }
    }

    FocusDismissal {
        anchors.topMargin: titlePane.height
        fieldsAndListsOnly: true
    }

    function moveDivider(position: real) {
        if (!split)
            return
        const y = edge(position)
        const lowerDistance = minimumTop - y
        const upperDistance = y - maximumTop
        const upperRoom = available - maximumTop
        // Dragging past half the minimum extent collapses the pane. Retain the
        // last open split so showing both panes can restore it exactly.
        const collapseTop = y <= 0 || (lowerDistance > minimumTop / 2
                                        && lowerDistance >= Math.min(40, minimumTop))
        const collapseBottom = y >= available || (upperDistance > upperRoom / 2
                                                    && upperDistance >= Math.min(40, upperRoom))
        if (!collapseTop && !collapseBottom)
            trackHeightAfterDrag = Math.max(minimumTop, Math.min(maximumTop, y))
        else if (tracksShown && editorShown && trackHeightAfterDrag < 0)
            trackHeightAfterDrag = topExtent
        tracksShown = !collapseTop
        editorShown = !collapseBottom
        host.panelsDragged(tracksShown, editorShown)
    }

    // Popups capture this layer behind their translucent card for backdrop blur.
    // The overlay lives outside this item, so the capture never includes a popup.
    Item {
        id: workspaceBackdrop
        objectName: "workspaceBackdrop"
        anchors.fill: parent

        Item {
            id: titlePane
            width: workspace.viewportWidth
            height: Math.min(workspace.height, workspace.titleHeight)
        }
        component Panel: Rectangle {
            id: pane
            required property QtObject controller
            x: workspace.inset
            width: Math.max(0, workspace.viewportWidth - 2 * x)
            color: Theme.surfacePanel

            // Keep the outline above the clipped contents so a child cannot cover it.
            Shape {
                id: outline
                z: 1
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                readonly property real radius: UiMetrics.itemRadius

                // Mask only the corners, keeping the editor canvases in the scene graph.
                ShapePath {
                    strokeWidth: -1
                    fillColor: Theme.surfaceWindow
                    PathRectangle { width: outline.width; height: outline.height }
                    PathRectangle {
                        width: outline.width
                        height: outline.height
                        radius: outline.radius
                    }
                }
                ShapePath {
                    id: border
                    fillColor: "transparent"
                    // Translucent theme borders always blend with the panel surface,
                    // even when the last column of a child reaches the outline.
                    strokeColor: Qt.tint(Theme.surfacePanel, pane.controller?.active
                                        ? Theme.borderStrong : Theme.borderSubtle)
                    strokeWidth: workspace.edge(1)
                    PathRectangle {
                        width: outline.width
                        height: outline.height
                        radius: outline.radius
                        strokeAdjustment: border.strokeWidth
                    }
                }
            }
        }
        Panel {
            id: trackPane
            controller: workspace.host.tracks
            y: titlePane.height
            height: workspace.topExtent
            visible: workspace.hasTracks && workspace.tracksShown
        }
        Panel {
            id: editorPane
            controller: workspace.host.editor
            y: trackPane.y + trackPane.height + (workspace.split ? workspace.dividerHeight : 0)
            height: workspace.bottomExtent
            visible: workspace.hasEditor && workspace.editorShown
        }
        MouseArea {
            id: divider
            objectName: "workspaceDivider"
            property real pressOffset: 0
            x: trackPane.x
            y: trackPane.y + trackPane.height
            width: trackPane.width
            height: workspace.dividerHeight
            visible: workspace.split
            cursorShape: Qt.SplitVCursor
            hoverEnabled: true
            preventStealing: true
            acceptedButtons: Qt.LeftButton
            Accessible.role: Accessible.Splitter
            Accessible.name: qsTr("Resize editor panels")
            Accessible.onIncreaseAction: workspace.moveDivider(workspace.topExtent + 10)
            Accessible.onDecreaseAction: workspace.moveDivider(workspace.topExtent - 10)
            onPressed: (mouse) => pressOffset = mouse.y
            onPositionChanged: (mouse) => {
                if (pressed)
                    workspace.moveDivider(mapToItem(workspace, mouse.x, mouse.y).y
                                          - pressOffset - titlePane.height)
            }
            SplitterHighlight {
                width: parent.width
                height: 2
                anchors.verticalCenter: parent.verticalCenter
                highlighted: divider.containsMouse || divider.pressed
            }
        }
    }
}
