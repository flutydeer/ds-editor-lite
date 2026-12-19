pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import DsEditor.Controls

Item {
    id: strip
    required property QtObject controller
    readonly property var entries: controller?.entries ?? []
    readonly property int minimumWidth: controller?.minimumWidth ?? 0
    readonly property font menuFont: controller?.menuFont ?? Qt.application.font
    Layout.minimumWidth: minimumWidth
    readonly property QtObject presenter: controller?.presenter ?? null
    readonly property bool windowBlocked: controller?.windowBlocked ?? false
    property var liveMenu: null
    property var sessionMenus: []
    readonly property int activeIndex: liveMenu ? liveMenu.anchorIndex : -1
    Accessible.role: Accessible.MenuBar
    onWindowBlockedChanged: if (windowBlocked) dismissMenu()
    onVisibleChanged: if (!visible) dismissMenu()
    onWindowChanged: dismissMenu()
    Connections {
        target: strip.presenter
        function onMenuRequested(index, source) { strip.showMenu(index, source) }
        function onDismissRequested() { strip.dismissMenu() }
    }

    function showMenu(index: int, source: QtObject) {
        const anchor = buttons.itemAt(index)
        if (!anchor || !source || !presenter)
            return
        if (liveMenu && liveMenu.sourceMenu === source) {
            if (presenter.keyboardNavigation)
                liveMenu.firstEnabled()
            else
                dismissMenu()
            return
        }
        const previous = liveMenu
        let popup = sessionMenus.find(menu => menu.sourceMenu === source)
        if (!popup) {
            popup = tree.createObject(strip, {
                strip: strip, presenter: presenter, sourceMenu: source
            })
            sessionMenus.push(popup)
        }
        popup.title = anchor.text
        popup.anchorIndex = index
        popup.rebuild()
        liveMenu = popup
        if (previous)
            previous.dismiss()
        popup.openBelow(anchor)
    }
    function adjacent(direction: int) {
        for (let step = 1; step <= entries.length; ++step) {
            const index = (activeIndex + entries.length + direction * step) % entries.length
            if (entries[index].enabled) {
                presenter.request(index, true)
                return
            }
        }
    }
    function prewarmMenu(index: int, source: QtObject): bool {
        const anchor = buttons.itemAt(index)
        if (!anchor || !source || !presenter)
            return false
        let popup = sessionMenus.find(menu => menu.sourceMenu === source)
        if (!popup) {
            popup = tree.createObject(strip, {
                strip: strip, presenter: presenter, sourceMenu: source
            })
            if (!popup)
                return false
            sessionMenus.push(popup)
        }
        popup.title = anchor.text
        popup.anchorIndex = index
        return popup.prewarm(anchor)
    }
    function finishedMenu(popup: QtObject) {
        if (liveMenu === popup)
            liveMenu = null
    }
    function dismissMenu() {
        if (liveMenu)
            liveMenu.close()
    }
    Component {
        id: tree
        ApplicationMenuPopup { keyboardNavigation: presenter.keyboardNavigation }
    }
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
                || (hovered && !strip.liveMenu && strip.Window.active))
            Accessible.role: Accessible.MenuItem
            Accessible.name: modelData.accessibleText
            Accessible.onPressAction: strip.presenter.request(index, false)
            onPressed: strip.presenter.request(index, false)
            background: ControlSurface {
                fill: entry.highlighted ? Theme.controlFillDefault : "transparent"
                radius: 6
            }
            contentItem: Item {
                MnemonicLabel {
                    visible: !entry.modelData.overflow
                    anchors.fill: parent
                    sourceText: entry.text
                    underline: !!strip.controller?.showMnemonics
                    font: strip.menuFont
                    color: entry.enabled ? Theme.textPrimary : Theme.controlForegroundDisabled
                    horizontalAlignment: Qt.AlignHCenter
                }
                EditorIcon {
                    visible: entry.modelData.overflow
                    x: Math.floor((parent.width - width) / 2)
                    y: Math.floor((parent.height - height) / 2)
                    glyph: visible ? "more_horizontal_24_regular" : ""
                }
            }
        }
    }
}
