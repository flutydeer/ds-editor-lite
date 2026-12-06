pragma ComponentBehavior: Bound
import QtQuick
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
    required property font controlFont
    readonly property alias keyboardFocusArea: rows
    property var colors: ({})
    property var trackColors: []
    property point windowOrigin
    property bool hasHostBackdrop: false
    property int originalColor: -1
    property TrackControl popupTrack
    property Item hintedSinger
    property bool highContrast: Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast
    property int narrowHeight: 72
    property point dragPreviewOrigin
    property var dragPreview
    // Headless window systems may activate every new window, including tooltips.
    readonly property bool dragPreviewUsesWindow: Qt.platform.pluginName !== "minimal"
                                                 && Qt.platform.pluginName !== "offscreen"
    readonly property bool dragPreviewReady: !!dragPreview?.image && tracks.dragRow === dragPreview.row
    clip: true
    focus: true

    function color(key: string): color { return colors[key] ?? "transparent" }
    function ensureSize() { tracks.setViewportSize(Qt.size(width, height)) }
    onWidthChanged: ensureSize()
    onHeightChanged: ensureSize()
    Component.onCompleted: ensureSize()

    function openTrackMenu(track, point) {
        if (!track || trackMenu.opened) return
        hintedSinger = null
        popupTrack = track
        originalColor = track.paletteIndex
        trackMenu.openAt(sidebar, point)
    }
    function openSingers(track, button) {
        if (!track || singers.visible) return
        // Withdraw the higher native tooltip before exposing the menu window.
        hintedSinger = null
        popupTrack = track
        singers.opener = button
        singers.setEntries(track.singerMenu())
        singers.openBelow(button)
    }
    function revealRow(index) {
        if (index < 0 || index >= tracks.trackCount)
            return
        tracks.currentRow = index
        rows.positionViewAtIndex(index, ListView.Contain)
        tracks.scrollOffset = rows.contentY
    }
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
                openTrackMenu(row, Qt.point(24, tracks.rowRect(tracks.currentRow).y + 20))
                event.accepted = true
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: sidebar.color("surface.panel")
        visible: !sidebar.hasHostBackdrop
    }

    component TrackToggle: ChannelToggle {
        required property TrackControl track
        alignToScenePixelCenters: true
        originRoot: sidebar
        rootOrigin: sidebar.windowOrigin
        colors: sidebar.colors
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
            readonly property color overlay: index === sidebar.tracks.currentRow ? sidebar.color("selection.inactiveFill")
                : rowHover.hovered ? sidebar.color("editor.trackHover") : "transparent"
            readonly property color fill: Qt.tint(sidebar.color("surface.panel"), overlay)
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
                onTapped: eventPoint => sidebar.openTrackMenu(row.track, row.mapToItem(sidebar, eventPoint.position))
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
                    color: sidebar.color("text.primary")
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
                readonly property bool hintActive: hovered && !down && !singers.visible && !trackMenu.visible
                onHintActiveChanged: {
                    if (hintActive) sidebar.hintedSinger = singer
                    else if (sidebar.hintedSinger === singer) sidebar.hintedSinger = null
                }
                HoverHandler { id: singerHover }
                onClicked: sidebar.openSingers(row.track, singer)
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
                        color: sidebar.color(singer.enabled ? "text.primary" : "control.foreground.disabled")
                        backgroundColor: Qt.tint(row.fill, singer.hovered ? sidebar.color("control.fill.hover") : "transparent")
                        clipGlyphs: true
                    }
                    ScreenPixmapIcon {
                        anchors.right: parent.right
                        width: 28
                        height: parent.height
                        originRoot: sidebar
                        rootOrigin: sidebar.windowOrigin
                        glyph: "chevron_down_16_regular"
                        tint: sidebar.color(singer.enabled ? "text.primary" : "control.foreground.disabled")
                    }
                }
                background: Rectangle {
                    color: singer.hovered ? sidebar.color("control.fill.hover") : "transparent"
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
                backgroundColor: sidebar.color("meter.trackBack")
                dimmedColor: "transparent"
                clippedColor: sidebar.color("meter.clipped")
                safeColor: sidebar.color("meter.safe")
                warnColor: sidebar.color("meter.warning")
                criticalColor: sidebar.color("meter.critical")
                currentValueColor: sidebar.color("meter.readout")
                peakHoldColor: sidebar.color("meter.peakHold")
                onClipResetRequested: row.track?.resetClipIndicator()
            }
            TrackSeparatorItem {
                width: parent.width
                height: 1
                y: parent.height - height
                placement: TrackSeparatorItem.RowBottom
                rasterOrigin: Geometry.screenOrigin(this, sidebar, sidebar.windowOrigin)
                color: sidebar.color("border.subtle")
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
                color: sidebar.color("border.subtle")
            }
        }
    }
    TrackSidebarGrip {
        id: grip
        objectName: "trackGrip"
        trackList: sidebar.tracks
        width: 25
        height: Math.max(0, Math.min(parent.height, Math.round(sidebar.tracks.trackCount * sidebar.tracks.rowHeight) - sidebar.tracks.scrollOffset))
        onMousePreviewChanged: (row, globalOrigin) => sidebar.updateMousePreview(row, globalOrigin)
    }
    component DragImage: TrackSidebarPreview {
        opacity: 0.65
        background: Qt.tint(sidebar.color("surface.window"), sidebar.color("surface.panel"))
        snapshot: sidebar.dragPreview?.image ?? null
    }
    DragImage {
        objectName: "trackDragPreviewItem"
        readonly property point localOrigin: sidebar.mapFromGlobal(sidebar.dragPreviewOrigin)
        visible: !sidebar.dragPreviewUsesWindow && sidebar.dragPreviewReady
        x: localOrigin.x
        y: localOrigin.y
        width: sidebar.dragPreview?.width ?? 1
        height: sidebar.dragPreview?.height ?? 1
    }
    Window {
        objectName: "trackDragPreview"
        flags: Qt.ToolTip | Qt.FramelessWindowHint | Qt.WindowTransparentForInput
               | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
        transientParent: sidebar.Window.window
        visible: sidebar.dragPreviewUsesWindow && sidebar.dragPreviewReady
        x: Math.round(sidebar.dragPreviewOrigin.x)
        y: Math.round(sidebar.dragPreviewOrigin.y)
        width: Math.round(sidebar.dragPreview?.width ?? 1)
        height: Math.round(sidebar.dragPreview?.height ?? 1)
        color: "transparent"
        DragImage {
            anchors.fill: parent
        }
    }
    Rectangle {
        objectName: "trackDropIndicator"
        visible: sidebar.tracks.dropIndicatorY >= 0
        y: sidebar.tracks.dropIndicatorY
        width: parent.width
        height: 2
        color: sidebar.color("editor.dropIndicator")
    }

    Connections {
        target: sidebar.popupTrack
        function onSingerMenuInvalidated() {
            if (singers.visible)
                singers.close()
        }
    }

    ScreenToolTip {
        objectName: "trackSingerHint"
        parent: sidebar.hintedSinger ?? sidebar
        pointerPosition: sidebar.hintedSinger ? sidebar.hintedSinger.hintPosition : Qt.point(0, 0)
        text: sidebar.hintedSinger ? sidebar.hintedSinger.text : ""
        colors: sidebar.colors
        visible: sidebar.visible && !singers.visible && !trackMenu.visible
                 && sidebar.hintedSinger !== null && text.length > 0
    }
    QuickActionMenu {
        id: singers
        objectName: "trackSingerMenu"
        property Item opener
        colors: sidebar.colors
        controlFont: sidebar.controlFont
        onClosed: {
            sidebar.presentation.restoreSingerFocus(opener)
            opener = null
        }
    }
    QuickActionMenu {
        id: trackMenu
        objectName: "trackRowMenu"
        controlFont: sidebar.controlFont
        colors: sidebar.colors
        FontMetrics { id: menuMetrics; font: sidebar.controlFont }
        measuredWidth: rowWidth(Math.ceil(Math.max(menuMetrics.advanceWidth(insertChoice.text),
                                                   menuMetrics.advanceWidth(removeChoice.text),
                                                   menuMetrics.advanceWidth(colorMenu.title))), true, 20)
        QuickMenuChoice {
            id: insertChoice
            colors: sidebar.colors
            menuFont: sidebar.controlFont
            objectName: "insertTrack"
            text: qsTranslate("TrackControlView", "Insert new track")
            glyph: "add_16_regular"
            onTriggered: if (sidebar.popupTrack) sidebar.popupTrack.insertAfter()
        }
        QuickMenuChoice {
            id: removeChoice
            colors: sidebar.colors
            menuFont: sidebar.controlFont
            objectName: "removeTrack"
            text: qsTranslate("TrackControlView", "Delete")
            glyph: "delete_16_regular"
            onTriggered: if (sidebar.popupTrack) sidebar.popupTrack.remove()
        }
        Basic.Menu {
            id: colorMenu
            width: swatchGrid.implicitWidth + leftPadding + rightPadding
            objectName: "trackColorMenu"
            readonly property string glyph: "color_16_regular"
            title: qsTranslate("TrackControlView", "Track color")
            popupType: Basic.Popup.Window
            padding: 6
            onClosed: if (sidebar.popupTrack) sidebar.popupTrack.cancelColorPreview()
            background: PopupSurface { popup: colorMenu; color: sidebar.color("surface.popup"); border.color: sidebar.color("control.border.default") }
            Basic.MenuItem {
                id: swatchGrid
                implicitWidth: 104
                implicitHeight: 80
                leftPadding: 6
                rightPadding: 6
                topPadding: 6
                bottomPadding: 6
                background: Item {}
                contentItem: Grid {
                    id: colorGrid
                    property int hoverIndex: -1
                    columns: 4
                    spacing: 4
                    Repeater {
                        model: sidebar.trackColors
                        delegate: Rectangle {
                            id: swatch
                            required property int index
                            required property color modelData
                            objectName: "trackColor" + index
                            width: 20
                            height: 20
                            radius: 4
                            color: modelData
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -1
                                radius: 5
                                color: "transparent"
                                border.width: 1.5
                                border.color: swatch.index === sidebar.originalColor ? sidebar.color("text.emphasis")
                                              : sidebar.color("control.foreground.disabled")
                                visible: swatch.index === sidebar.originalColor || colorGrid.hoverIndex === swatch.index || swatch.activeFocus
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Track color %1").arg(index + 1)
                            function choose() {
                                if (sidebar.popupTrack)
                                    sidebar.popupTrack.chooseColor(index)
                                colorMenu.close()
                                trackMenu.close()
                            }
                            TapHandler { onTapped: swatch.choose() }
                            activeFocusOnTab: true
                            Keys.onSpacePressed: choose()
                            Accessible.onPressAction: choose()
                        }
                    }
                    HoverHandler {
                        id: gridHover
                        property point cursorPoint: point.position
                        function updateIndex() {
                            const p = cursorPoint
                            const col = Math.floor((p.x + 2) / 24)
                            const row = Math.floor((p.y + 2) / 24)
                            colorGrid.hoverIndex = hovered && row >= 0 && row < 3 && col >= 0 && col < 4 ? row * 4 + col : -1
                            if (sidebar.popupTrack) {
                                if (colorGrid.hoverIndex >= 0) sidebar.popupTrack.previewColor(colorGrid.hoverIndex)
                                else sidebar.popupTrack.cancelColorPreview()
                            }
                        }
                        onCursorPointChanged: updateIndex()
                        onHoveredChanged: updateIndex()
                    }
                }
            }
        }
    }
}
