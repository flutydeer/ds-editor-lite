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

    RowNavigation {
        id: navigation
        view: rows
        currentRow: sidebar.tracks.currentRow
        rowHeight: sidebar.tracks.rowHeight
        onNavigate: row => sidebar.tracks.revealRow(row)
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
        ScrollGesture {
            viewport: rows
            handleWheel: false
            onPositionRequested: offset => sidebar.tracks.followListPan(offset.y)
        }
        currentIndex: -1

        function modelScrollOrigin() {
            // ListView can reposition its origin when keeping a visible row in place.
            const first = itemAt(width / 2, contentY)
            if (!first)
                return originY
            return first.y - sidebar.tracks.rowLayout.top(first.index)
        }

        function syncScrollFromTracks() {
            const position = modelScrollOrigin() + sidebar.tracks.scrollOffset
            if (Math.abs(contentY - position) > 0.001)
                contentY = position
        }

        function alignScroll() {
            if (!moving)
                syncScrollFromTracks()
        }
        // The list stays in charge until its native rebound finishes.
        onContentYChanged: if (moving)
            sidebar.tracks.followListPan(contentY - modelScrollOrigin())
        onContentHeightChanged: alignScroll()
        // ListView can move its origin during layout. Compensate before this frame is drawn.
        onOriginYChanged: alignScroll()
        onMovementEnded: {
            sidebar.tracks.scrollOffset = contentY - modelScrollOrigin()
            alignScroll()
        }
        Connections {
            target: sidebar.tracks
            function onScrollOffsetChanged() { rows.alignScroll() }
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
            height: sidebar.tracks.rowLayout.height(index)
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
            RowTapHandler {
                view: sidebar
                onActivated: sidebar.tracks.currentRow = row.index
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
            height: sidebar.tracks.rowLayout.height(sidebar.tracks.trackCount)
        }
    }
    ReorderGrip {
        objectName: "trackGrip"
        width: UiMetrics.compactHeight + 1
        height: Math.max(0, Math.min(parent.height,
            sidebar.tracks.rowLayout.top(sidebar.tracks.trackCount) - scrollOffset))
        view: rows
        rowHeight: sidebar.tracks.rowHeight
        scrollOffset: sidebar.tracks.scrollOffset
        reorder: sidebar.tracks.reorder
        onRowPressed: row => sidebar.tracks.currentRow = row
    }
    TrackDragPreview {
        anchors.fill: parent
        reorder: sidebar.tracks.reorder
        rowLayout: sidebar.tracks.rowLayout
    }
    RowDropIndicator {
        objectName: "trackDropIndicator"
        visible: boundaryY >= 0
        boundaryY: sidebar.tracks.reorder.boundaryY
        color: Theme.editorDropIndicator
    }

    TrackSidebarMenus {
        id: menus
        sidebar: parent
        presentation: sidebar.presentation
        controlFont: sidebar.controlFont
    }
}
