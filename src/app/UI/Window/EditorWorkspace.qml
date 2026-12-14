import QtQuick
import DsEditor.Controls

ScreenRoot {
    id: workspace

    required property QtObject host
    readonly property alias divider: divider
    readonly property int titleHeight: host.titleHeight
    readonly property int inset: host.panelInset
    readonly property int dividerHeight: host.dividerHeight
    Component.onCompleted: host.attachPanes(titlePane, trackPane, editorPane)

    property int trackHeightAfterDrag: -1
    property bool tracksShown: true
    property bool editorShown: true

    readonly property bool split: workspace.host.hasTracks && workspace.host.hasEditor
    readonly property int available: Math.max(0, height - titlePane.height - inset
                                                 - (split ? dividerHeight : 0))
    readonly property int minimumTop: Math.min(workspace.host.minimumTrackHeight,
                                               Math.max(0, available - workspace.host.minimumEditorHeight))
    readonly property int maximumTop: Math.max(minimumTop, available - workspace.host.minimumEditorHeight)
    readonly property int topExtent: !workspace.host.hasTracks || !tracksShown ? 0
        : !workspace.host.hasEditor || !editorShown ? available
        : Math.min(maximumTop, Math.max(minimumTop,
                   trackHeightAfterDrag < 0 ? workspace.host.preferredTrackHeight : trackHeightAfterDrag))
    readonly property int bottomExtent: workspace.host.hasEditor && editorShown ? available - topExtent : 0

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
        const y = Math.round(position)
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

    Item {
        id: titlePane
        width: workspace.width
        height: Math.min(workspace.height, workspace.titleHeight)
    }
    Item {
        id: trackPane
        x: workspace.inset
        y: titlePane.height
        width: Math.max(0, workspace.width - 2 * x)
        height: workspace.topExtent
        visible: workspace.host.hasTracks && workspace.tracksShown
        clip: true
    }
    Item {
        id: editorPane
        x: workspace.inset
        y: trackPane.y + trackPane.height + (workspace.split ? workspace.dividerHeight : 0)
        width: trackPane.width
        height: workspace.bottomExtent
        visible: workspace.host.hasEditor && workspace.editorShown
        clip: true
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
