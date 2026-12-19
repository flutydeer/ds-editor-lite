pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Tracks
import DsEditor.Controls
import "qrc:/ui/Viewport.js" as Viewport

PixelAlignedRect {
    id: sidebar
    implicitWidth: 256
    implicitHeight: 192
    required property TrackListModel tracks
    required property QtObject presentation
    readonly property font controlFont: ControlStyle.controlFont
    readonly property alias keyboardFocusArea: rows
    property bool hasHostBackdrop: false
    property int narrowHeight: 72
    color: hasHostBackdrop ? "transparent" : Theme.surfacePanel
    clip: true
    focus: true

    function ensureSize() { tracks.setViewportSize(Qt.size(width, height)) }
    onWidthChanged: ensureSize()
    onHeightChanged: ensureSize()
    Component.onCompleted: ensureSize()

    function revealRow(index) {
        if (index < 0 || index >= tracks.trackCount)
            return
        tracks.currentRow = index
        rows.positionViewAtIndex(index, ListView.Contain)
        tracks.scrollOffset = rows.contentY - rows.modelScrollOrigin()
    }
    RowNavigation {
        id: navigation
        view: rows
        currentRow: sidebar.tracks.currentRow
        rowHeight: sidebar.tracks.rowHeight
        onNavigate: row => sidebar.revealRow(row)
    }
    Keys.onPressed: event => navigation.handle(event)

    ContextMenuTarget {
        target: sidebar
        onRequested: position => {
            const index = sidebar.tracks.rowAt(position)
            menus.openTrackMenu(sidebar.tracks.trackAt(index), position)
        }
        onKeyboardRequested: {
            const index = sidebar.tracks.currentRow
            const rect = sidebar.tracks.rowRect(index)
            menus.openTrackMenu(sidebar.tracks.trackAt(index),
                                Qt.point(rect.x + rect.width / 2, rect.y + rect.height / 2))
        }
    }

    component TrackToggle: ChannelToggle {
        required property TrackControl track
        font: sidebar.controlFont
        active: track ? (muteButton ? track.muted : track.solo) : false
        onClicked: {
            if (muteButton) track?.toggleMute()
            else track?.toggleSolo()
        }
    }

    ListView {
        id: rows
        anchors.fill: parent
        model: sidebar.tracks
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: -1

        function rowHeightAt(index: int): int {
            const height = sidebar.tracks.rowHeight
            return Math.round((index + 1) * height) - Math.round(index * height)
        }

        function modelScrollOrigin() {
            // ListView can reposition its origin when keeping a visible row in place.
            const first = itemAt(width / 2, contentY)
            if (!first)
                return originY
            const modelTop = sidebar.tracks.rowRect(first.index).y + sidebar.tracks.scrollOffset
            return first.y - modelTop
        }

        function syncScrollFromTracks() {
            const position = modelScrollOrigin() + sidebar.tracks.scrollOffset
            if (Math.abs(contentY - position) > 0.001)
                contentY = position
        }

        function alignScroll() {
            if (!dragging && !flicking)
                syncScrollFromTracks()
        }
        onContentYChanged: if (dragging || flicking)
            sidebar.tracks.scrollOffset = contentY - modelScrollOrigin()
        onContentHeightChanged: Qt.callLater(alignScroll)
        // ListView can move its origin during layout. Compensate before this frame is drawn.
        onOriginYChanged: alignScroll()
        onMovementEnded: alignScroll()
        Connections {
            target: sidebar.tracks
            function onScrollOffsetChanged() { rows.syncScrollFromTracks() }
        }
        delegate: Item {
            id: row
            objectName: "trackControlRow"
            required property int index
            required property TrackControl track
            visible: !!track
            enabled: !!track
            readonly property string trackName: track?.name ?? ""
            readonly property color indexColor: track?.indexColor ?? "transparent"
            width: rows.width
            height: rows.rowHeightAt(index)
            readonly property real bodyHeight: Math.max(0, height
                - Viewport.aligned(separator.height, Screen.devicePixelRatio))
            readonly property color overlay: index === sidebar.tracks.currentRow ? Theme.selectionInactiveFill
                : rowHover.hovered ? Theme.editorTrackHover : "transparent"
            readonly property bool narrow: sidebar.tracks.rowHeight < sidebar.narrowHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: (index + 1).toLocaleString(Qt.locale(), "f", 0) + " " + trackName
            Accessible.selected: sidebar.tracks.currentRow === index
            Rectangle { anchors.fill: parent; color: row.overlay }
            HoverHandler { id: rowHover }
            TapHandler {
                gesturePolicy: TapHandler.DragThreshold
                onTapped: { sidebar.tracks.currentRow = row.index; sidebar.forceActiveFocus(Qt.MouseFocusReason) }
            }
            ControlSurface {
                id: badge
                x: 1
                width: UiMetrics.compactHeight
                height: row.bodyHeight
                alignFill: true
                topRightRadius: 0
                bottomRightRadius: 0
                fill: row.indexColor
            }
            ThemedLabel {
                objectName: "trackIndex"
                anchors.fill: badge
                text: (row.index + 1).toLocaleString(Qt.locale(), "f", 0)
                font: sidebar.controlFont
                color: row.track?.indexTextColor ?? "transparent"
                horizontalAlignment: Qt.AlignHCenter
            }
            Item {
                id: label
                readonly property string text: row.trackName
                objectName: "leTrackName"
                x: 29
                y: 8
                width: Math.max(0, mute.x - 4 - x)
                height: UiMetrics.compactHeight
                Accessible.name: row.trackName
                Accessible.role: Accessible.EditableText
                Accessible.onPressAction: sidebar.tracks.editName(row.index, sidebar, label)
                ThemedLabel {
                    x: 8
                    width: Math.max(0, parent.width - x)
                    height: parent.height
                    text: row.trackName
                    font: sidebar.controlFont
                    color: Theme.textPrimary
                    elide: Qt.ElideRight
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: sidebar.tracks.currentRow = row.index
                    onDoubleClicked: sidebar.tracks.editName(row.index, sidebar, label)
                }
            }
            TrackToggle {
                id: mute
                objectName: "btnMute"
                x: solo.x - 28
                y: 8
                muteButton: true
                track: row.track
            }
            TrackToggle {
                id: solo
                objectName: "btnSolo"
                x: row.width - 12 - 8 - width
                y: 8
                muteButton: false
                track: row.track
            }
            Basic.Button {
                id: singer
                objectName: "cbSinger"
                x: 27
                y: 37
                width: Math.max(0, row.width - x - 12 - 2)
                height: 25
                padding: 0
                visible: !row.narrow
                enabled: row.track?.singerAvailable ?? false
                hoverEnabled: true
                text: row.track?.singerLabel ?? ""
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: text
                readonly property point hintPosition: singerHover.point.position
                readonly property bool hintActive: hovered && !down && !menus.menuVisible
                onHintActiveChanged: {
                    if (hintActive) menus.hintedSinger = singer
                    else if (menus.hintedSinger === singer) menus.hintedSinger = null
                }
                HoverHandler { id: singerHover }
                onClicked: menus.openSingers(row.track, singer)
                contentItem: Item {
                    ThemedLabel {
                        x: 8
                        width: Math.max(0, parent.width - 36)
                        height: parent.height
                        text: singer.text
                        font: sidebar.controlFont
                        color: singer.enabled ? Theme.textPrimary : Theme.controlForegroundDisabled
                        clip: true
                    }
                    EditorIcon {
                        anchors.right: parent.right
                        width: UiMetrics.controlHeight
                        height: parent.height
                        glyph: "chevron_down_16_regular"
                        tint: singer.enabled ? Theme.textPrimary : Theme.controlForegroundDisabled
                    }
                }
                background: Rectangle {
                    color: singer.hovered ? Theme.controlFillHover : "transparent"
                    radius: UiMetrics.fieldRadius
                }
            }
            LevelMeter {
                objectName: "trackLevel"
                anchors.right: parent.right
                width: 12
                height: row.bodyHeight
                viewModel: row.track?.levels ?? null
                padding: 0
                showValueWhenHover: false
                dimmedColor: "transparent"
                onClipResetRequested: row.track?.resetClipIndicator()
            }
            PixelAlignedRect {
                id: separator
                width: parent.width
                height: 1
                y: parent.height - height
                edge: Qt.BottomEdge
                color: Theme.borderSubtle
            }
        }
        footer: Item {
            objectName: "trackAppendSlotView"
            width: rows.width
            height: rows.rowHeightAt(sidebar.tracks.trackCount)
        }
    }
    Item {
        id: grip
        objectName: "trackGrip"
        width: 25
        height: Math.max(0, Math.min(parent.height, Math.round(sidebar.tracks.trackCount * sidebar.tracks.rowHeight) - sidebar.tracks.scrollOffset))

        HoverHandler { cursorShape: Qt.OpenHandCursor }
        TapHandler {
            gesturePolicy: TapHandler.WithinBounds
            onPressedChanged: if (pressed) {
                rows.cancelFlick()
                sidebar.tracks.currentRow = sidebar.tracks.rowAt(point.position)
            }
        }
        DragHandler {
            id: drag
            target: null
            property point previewOffset
            function updateDrop(position: point) {
                const row = sidebar.tracks.dragRow
                if (row < 0)
                    return
                if (centroid.device.type === PointerDevice.Mouse)
                    preview.updateMousePreview(row, grip.mapToGlobal(
                        position.x - previewOffset.x, position.y - previewOffset.y))
                sidebar.tracks.moveReorder(position)
            }
            onGrabChanged: (transition, point) => {
                if (transition === PointerDevice.GrabExclusive) {
                    const start = grip.mapFromItem(null, point.scenePressPosition)
                    const row = sidebar.tracks.rowAt(start)
                    previewOffset = Qt.point(start.x, start.y - sidebar.tracks.rowRect(row).y)
                    sidebar.tracks.beginReorder(row, start)
                    updateDrop(grip.mapFromItem(null, point.scenePosition))
                } else if (transition === PointerDevice.UngrabExclusive) {
                    sidebar.tracks.endReorder(grip.mapFromItem(null, point.scenePosition))
                } else if (transition === PointerDevice.CancelGrabExclusive) {
                    sidebar.tracks.cancelReorder()
                }
            }
            onTranslationChanged: if (active) updateDrop(centroid.position)
            onActiveChanged: if (!active) preview.dragPreview = null
        }
    }
    TrackDragPreview {
        id: preview
        anchors.fill: parent
        tracks: sidebar.tracks
        rows: sidebar.keyboardFocusArea
    }
    RowDropIndicator {
        objectName: "trackDropIndicator"
        visible: boundaryY >= 0
        boundaryY: sidebar.tracks.dropBoundaryY
        color: Theme.editorDropIndicator
    }

    TrackSidebarMenus {
        id: menus
        sidebar: parent
        presentation: sidebar.presentation
        controlFont: sidebar.controlFont
    }
}
