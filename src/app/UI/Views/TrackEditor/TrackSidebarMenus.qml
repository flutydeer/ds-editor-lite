pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Tracks
import QtQuick.Controls.Basic as Basic

Item {
    id: menus
    required property Item sidebar
    required property QtObject presentation
    required property font controlFont
    readonly property bool menuVisible: singers.visible || trackMenu.visible
    property int originalColor: -1
    property TrackControl popupTrack
    property Item hintedSinger

    Connections {
        target: menus.presentation
        function onMenuRequested(track, position) { menus.openTrackMenu(track, position) }
    }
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
    Connections {
        target: menus.popupTrack
        function onSingerMenuInvalidated() {
            if (singers.visible)
                singers.close()
        }
    }

    ScreenToolTip {
        objectName: "trackSingerHint"
        parent: menus.hintedSinger ?? menus.sidebar
        pointerPosition: menus.hintedSinger ? menus.hintedSinger.hintPosition : Qt.point(0, 0)
        text: menus.hintedSinger ? menus.hintedSinger.text : ""
        visible: menus.sidebar.visible && !singers.visible && !trackMenu.visible
                 && menus.hintedSinger !== null && text.length > 0
    }
    QuickActionMenu {
        id: singers
        objectName: "trackSingerMenu"
        property Item opener
        controlFont: menus.controlFont
        onClosed: {
            menus.presentation.restoreSingerFocus(opener)
            opener = null
        }
    }
    QuickActionMenu {
        id: trackMenu
        onVisibleChanged: menus.presentation.setTrackMenuVisible(visible)
        objectName: "trackRowMenu"
        controlFont: menus.controlFont
        FontMetrics { id: menuMetrics; font: menus.controlFont }
        measuredWidth: rowWidth(Math.ceil(Math.max(menuMetrics.advanceWidth(insertChoice.text),
                                                   menuMetrics.advanceWidth(removeChoice.text),
                                                   menuMetrics.advanceWidth(colorMenu.title))), true, 20)
        QuickMenuChoice {
            id: insertChoice
            menuFont: menus.controlFont
            objectName: "insertTrack"
            text: qsTranslate("TrackControlView", "Insert new track")
            glyph: "add_16_regular"
            onTriggered: if (menus.popupTrack) menus.popupTrack.insertAfter()
        }
        QuickMenuChoice {
            id: removeChoice
            menuFont: menus.controlFont
            objectName: "removeTrack"
            text: qsTranslate("TrackControlView", "Delete")
            glyph: "delete_16_regular"
            onTriggered: if (menus.popupTrack) menus.popupTrack.remove()
        }
        Basic.Menu {
            id: colorMenu
            width: swatchGrid.implicitWidth + leftPadding + rightPadding
            objectName: "trackColorMenu"
            readonly property string glyph: "color_16_regular"
            title: qsTranslate("TrackControlView", "Track color")
            popupType: Basic.Popup.Window
            padding: 6
            onClosed: if (menus.popupTrack) menus.popupTrack.cancelColorPreview()
            background: PopupSurface { popup: colorMenu; color: Theme.surfacePopup; outline: Theme.controlBorderDefault }
            Basic.MenuItem {
                id: swatchGrid
                readonly property int cellSide: 20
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
                        model: menus.presentation.trackColors
                        delegate: Rectangle {
                            id: swatch
                            required property int index
                            required property color modelData
                            objectName: "trackColor" + index
                            width: swatchGrid.cellSide
                            height: width
                            radius: 4
                            color: modelData
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -1
                                radius: 5
                                color: "transparent"
                                border.width: 1.5
                                border.color: swatch.index === menus.originalColor ? Theme.textEmphasis
                                              : Theme.controlForegroundDisabled
                                visible: swatch.index === menus.originalColor || colorGrid.hoverIndex === swatch.index || swatch.activeFocus
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTranslate("TrackSidebar", "Track color %1").arg(index + 1)
                            function choose() {
                                if (menus.popupTrack)
                                    menus.popupTrack.chooseColor(index)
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
                            const step = swatchGrid.cellSide + colorGrid.spacing
                            const col = Math.floor((p.x + colorGrid.spacing / 2) / step)
                            const row = Math.floor((p.y + colorGrid.spacing / 2) / step)
                            colorGrid.hoverIndex = hovered && row >= 0 && col >= 0 && col < colorGrid.columns
                                && row * colorGrid.columns + col < menus.presentation.trackColors.length
                                ? row * colorGrid.columns + col : -1
                            if (menus.popupTrack) {
                                if (colorGrid.hoverIndex >= 0) menus.popupTrack.previewColor(colorGrid.hoverIndex)
                                else menus.popupTrack.cancelColorPreview()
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
