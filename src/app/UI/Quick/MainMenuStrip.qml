pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Item {
    id: strip
    property var entries: []
    property int minimumWidth: 0
    Layout.minimumWidth: minimumWidth
    property font menuFont
    property point windowOrigin: Qt.point(0, 0)
    property color ink
    property color disabledInk
    property color activeFill
    property color surface
    property color iconColor
    property QtObject presenter
    property color popupSurface
    property color menuHover
    property color popupBorder
    property color separatorColor
    property bool windowBlocked: false
    property var liveMenu: null
    property var sessionMenus: []
    property int activeIndex: -1
    property bool menuOpen: false
    property bool showMnemonics: false
    signal menuRequested(int index, bool whileOpen)
    signal keyboardMenuRequested(int index)
    Accessible.role: Accessible.MenuBar

    function showMenu(index: int, source: QtObject, keyboard: bool) {
        const anchor = buttons.itemAt(index)
        if (!anchor || !source || !presenter)
            return
        if (liveMenu && liveMenu.sourceMenu === source) {
            if (keyboard)
                liveMenu.firstEnabled()
            return
        }
        const previous = liveMenu
        let popup = sessionMenus.find(menu => menu.sourceMenu === source)
        if (!popup) {
            popup = tree.createObject(strip, {
                strip: strip, presenter: presenter, sourceMenu: source, topLevel: true
            })
            sessionMenus.push(popup)
        }
        popup.title = anchor.text
        popup.selectFirst = keyboard
        popup.replacing = false
        popup.rebuild()
        liveMenu = popup
        menuOpen = true
        activeIndex = index
        if (previous) {
            previous.replacing = true
            previous.dismiss()
        }
        popup.openAt(anchor, PopupWindowStyle.below(anchor, Qt.size(popup.width, popup.height)))
    }
    function adjacent(direction: int) {
        for (let step = 1; step <= entries.length; ++step) {
            const index = (activeIndex + entries.length + direction * step) % entries.length
            if (entries[index].enabled) {
                keyboardMenuRequested(index)
                return
            }
        }
    }
    function finishedMenu(popup: QtObject) {
        if (liveMenu === popup) {
            liveMenu = null
            menuOpen = false
            activeIndex = -1
            for (const menu of sessionMenus)
                menu.destroy()
            sessionMenus = []
        }
    }
    function dismissMenu() {
        if (liveMenu)
            liveMenu.close()
    }
    Component { id: tree; ApplicationMenuPopup {} }
    Repeater {
        id: buttons
        model: strip.entries
        Basic.AbstractButton {
            id: entry
            required property int index
            required property var modelData
            x: modelData.rect.x
            y: modelData.rect.y
            width: modelData.rect.width
            height: modelData.rect.height
            text: modelData.text
            enabled: modelData.enabled
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            padding: 0
            readonly property bool highlighted: !strip.windowBlocked && (strip.activeIndex === index
                || (hovered && !strip.menuOpen && strip.Window.active))
            Accessible.role: Accessible.MenuItem
            Accessible.name: modelData.accessibleText
            Accessible.onPressAction: strip.menuRequested(index, false)
            onPressed: strip.menuRequested(index, false)
            background: ScreenControlShape {
                originRoot: strip
                rootOrigin: strip.windowOrigin
                fill: entry.highlighted ? strip.activeFill : "transparent"
                radius: 6
            }
            contentItem: Item {
                ScreenLabel {
                    visible: !entry.modelData.overflow
                    anchors.fill: parent
                    text: entry.text
                    mnemonicFlags: Qt.TextShowMnemonic | (strip.showMnemonics ? 0 : Qt.TextHideMnemonic)
                    font: strip.menuFont
                    color: entry.enabled ? strip.ink : strip.disabledInk
                    horizontalAlignment: Qt.AlignHCenter
                    originRoot: strip.Window.contentItem || strip
                    rootOrigin: Geometry.originOffset(strip, strip.windowOrigin)
                    backgroundColor: "transparent"
                    screenMaskOnAlpha: true
                    alignToScenePixelCenters: true
                }
                PixelAlignedImage {
                    visible: entry.modelData.overflow
                    width: 16
                    height: 16
                    x: Math.floor((parent.width - width) / 2)
                    y: Math.floor((parent.height - height) / 2)
                    source: visible ? "image://editor-icons/more_horizontal_24_regular/16/"
                        + strip.iconColor.toString().slice(1) + "/" + Screen.devicePixelRatio : ""
                }
            }
        }
    }
}
