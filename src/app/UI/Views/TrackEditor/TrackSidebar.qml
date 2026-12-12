pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Tracks
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Item {
    id: sidebar
    implicitWidth: 256
    implicitHeight: 192
    required property TrackListModel tracks
    required property QtObject presentation
    readonly property font controlFont: ScreenControlStyle.controlFont
    readonly property alias keyboardFocusArea: rows
    readonly property point windowOrigin: Geometry.sceneOrigin(sidebar)
    property bool hasHostBackdrop: false
    property int narrowHeight: 72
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
        tracks.scrollOffset = rows.contentY
    }
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
            revealRow(event.key === Qt.Key_Home ? 0 : tracks.trackCount - 1)
            event.accepted = true
        } else if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
            const count = Math.max(1, Math.floor(height / tracks.rowHeight))
            revealRow(Math.max(0, Math.min(tracks.trackCount - 1, tracks.currentRow
                      + (event.key === Qt.Key_PageDown ? count : -count))))
            event.accepted = true
        } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
            revealRow(Math.max(0, Math.min(tracks.trackCount - 1,
                      tracks.currentRow + (event.key === Qt.Key_Down ? 1 : -1))))
            event.accepted = true
        } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            const row = tracks.trackAt(tracks.currentRow)
            if (row) {
                menus.openTrackMenu(row, Qt.point(24, tracks.rowRect(tracks.currentRow).y + 20))
                event.accepted = true
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.surfacePanel
        visible: !sidebar.hasHostBackdrop
    }

    component TrackToggle: ChannelToggle {
        required property TrackControl track
        alignToScenePixelCenters: true
        originRoot: sidebar
        rootOrigin: sidebar.windowOrigin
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
        clip: true
        model: sidebar.tracks
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: -1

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
        onOriginYChanged: Qt.callLater(alignScroll)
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
            height: Math.round((index + 1) * sidebar.tracks.rowHeight) - Math.round(index * sidebar.tracks.rowHeight)
            readonly property color overlay: index === sidebar.tracks.currentRow ? Theme.selectionInactiveFill
                : rowHover.hovered ? Theme.editorTrackHover : "transparent"
            readonly property color fill: Qt.tint(Theme.surfacePanel, overlay)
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
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => menus.openTrackMenu(row.track, row.mapToItem(sidebar, eventPoint.position))
            }
            ScreenControlShape {
                x: 1
                width: 24
                height: Math.max(0, parent.height - 1)
                originRoot: sidebar
                rootOrigin: sidebar.windowOrigin
                radius: 4
                squareEdges: Qt.RightEdge
                fill: row.indexColor
            }
            ScreenLabel {
                objectName: "trackIndex"
                alignToScenePixelCenters: true
                x: 1
                width: 24
                height: Math.max(0, parent.height - 1)
                originRoot: sidebar
                rootOrigin: sidebar.windowOrigin
                text: (row.index + 1).toLocaleString(Qt.locale(), "f", 0)
                font: sidebar.controlFont
                color: row.track?.indexTextColor ?? "transparent"
                backgroundColor: row.indexColor
                horizontalAlignment: Qt.AlignHCenter
            }
            Item {
                id: label
                readonly property string text: row.trackName
                objectName: "leTrackName"
                x: 29
                y: 8
                width: Math.max(0, mute.x - 4 - x)
                height: 24
                Accessible.name: row.trackName
                Accessible.role: Accessible.EditableText
                Accessible.onPressAction: sidebar.tracks.editName(row.index, sidebar, label)
                ScreenLabel {
                    alignToScenePixelCenters: true
                    x: 8
                    width: Math.max(0, parent.width - x)
                    height: parent.height
                    originRoot: sidebar
                    rootOrigin: sidebar.windowOrigin
                    text: row.trackName
                    font: sidebar.controlFont
                    color: Theme.textPrimary
                    elide: Qt.ElideRight
                    backgroundColor: row.fill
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
                rowFill: row.fill
            }
            TrackToggle {
                id: solo
                objectName: "btnSolo"
                x: row.width - 12 - 8 - width
                y: 8
                muteButton: false
                track: row.track
                rowFill: row.fill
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
                    ScreenLabel {
                        alignToScenePixelCenters: true
                        x: 8
                        width: Math.max(0, parent.width - 36)
                        height: parent.height
                        originRoot: sidebar
                        rootOrigin: sidebar.windowOrigin
                        text: singer.text
                        font: sidebar.controlFont
                        color: singer.enabled ? Theme.textPrimary : Theme.controlForegroundDisabled
                        backgroundColor: Qt.tint(row.fill, singer.hovered ? Theme.controlFillHover : "transparent")
                        clipGlyphs: true
                    }
                    ScreenPixmapIcon {
                        anchors.right: parent.right
                        width: 28
                        height: parent.height
                        originRoot: sidebar
                        rootOrigin: sidebar.windowOrigin
                        glyph: "chevron_down_16_regular"
                        tint: singer.enabled ? Theme.textPrimary : Theme.controlForegroundDisabled
                    }
                }
                background: Rectangle {
                    color: singer.hovered ? Theme.controlFillHover : "transparent"
                    radius: 4
                }
            }
            LevelMeterItem {
                objectName: "trackLevel"
                anchors.right: parent.right
                width: 12
                height: Math.max(0, row.height - 1)
                viewModel: row.track?.levels ?? null
                padding: 0
                spacing: 1
                clipIndicatorLength: 6
                showValueWhenHover: false
                backgroundColor: Theme.meterTrackBack
                dimmedColor: "transparent"
                clippedColor: Theme.meterClipped
                safeColor: Theme.meterSafe
                warnColor: Theme.meterWarning
                criticalColor: Theme.meterCritical
                currentValueColor: Theme.meterReadout
                peakHoldColor: Theme.meterPeakHold
                onClipResetRequested: row.track?.resetClipIndicator()
            }
            TrackSeparatorItem {
                width: parent.width
                height: 1
                y: parent.height - height
                placement: TrackSeparatorItem.RowBottom
                rasterOrigin: Geometry.screenOrigin(this, sidebar, sidebar.windowOrigin)
                color: Theme.borderSubtle
            }
        }
        footer: Item {
            objectName: "trackAppendSlotView"
            width: rows.width
            height: Math.round(sidebar.tracks.rowHeight)
            TrackSeparatorItem {
                width: parent.width
                height: 1
                placement: TrackSeparatorItem.AppendTop
                rasterOrigin: Geometry.screenOrigin(this, sidebar, sidebar.windowOrigin)
                color: Theme.borderSubtle
            }
        }
    }
    TrackSidebarGrip {
        id: grip
        objectName: "trackGrip"
        trackList: sidebar.tracks
        width: 25
        height: Math.max(0, Math.min(parent.height, Math.round(sidebar.tracks.trackCount * sidebar.tracks.rowHeight) - sidebar.tracks.scrollOffset))
        onMousePreviewChanged: (row, globalOrigin) => preview.updateMousePreview(row, globalOrigin)
    }
    TrackDragPreview {
        id: preview
        anchors.fill: parent
        tracks: sidebar.tracks
        rows: sidebar.keyboardFocusArea
    }
    Rectangle {
        objectName: "trackDropIndicator"
        visible: sidebar.tracks.dropIndicatorY >= 0
        y: sidebar.tracks.dropIndicatorY
        width: parent.width
        height: 2
        color: Theme.editorDropIndicator
    }

    TrackSidebarMenus {
        id: menus
        sidebar: parent
        presentation: sidebar.presentation
        controlFont: sidebar.controlFont
    }
}
