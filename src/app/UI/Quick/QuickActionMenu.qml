pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "MenuContents.js" as MenuContents
import "MenuFactory.js" as MenuFactory

ThemedMenu {
    id: menu
    required property font controlFont
    property string accessibleTitle
    property Basic.Popup containingPopup
    property real measuredWidth: 114
    property var pendingEntries: null
    property bool entriesReady: false
    FontMetrics { id: measure; font: menu.controlFont }
    implicitWidth: measuredWidth + leftPadding + rightPadding
    font: controlFont

    function rowWidth(textWidth: real, hasChildren: bool, indicatorWidth: real): real {
        return 12 + (hasChildren ? 36 : 6) + Math.max(96, indicatorWidth + textWidth)
    }
    function ensureEntries() {
        if (entriesReady || pendingEntries === null)
            return
        const entries = pendingEntries
        pendingEntries = null
        setEntries(entries)
    }
    function sameLayout(entries) {
        if (entries.length !== count)
            return false
        for (let i = 0; i < entries.length; ++i) {
            const entry = entries[i]
            const item = itemAt(i)
            if (!item)
                return false
            if (entry.separator) {
                if ("command" in item || item.subMenu)
                    return false
            } else if (entry.hasChildren) {
                if (!item.subMenu)
                    return false
            } else if (item.subMenu || !("command" in item) || item.command !== entry.command) {
                return false
            }
        }
        return true
    }
    function updateEntries(entries) {
        for (let i = 0; i < entries.length; ++i) {
            const entry = entries[i]
            if (entry.separator)
                continue
            const item = itemAt(i)
            if (entry.hasChildren) {
                const nested = item.subMenu
                const title = entry.command ? entry.command.text : ""
                if (nested.title !== title)
                    nested.title = title
                nested.accessibleTitle = title
                if (nested.entriesReady)
                    nested.setEntries(entry.children)
                else
                    nested.pendingEntries = entry.children
            }
        }
    }
    function setEntries(entries) {
        pendingEntries = null
        if (count > 0 && sameLayout(entries))
            updateEntries(entries)
        else
            MenuContents.replace(menu, entries, createRow, createSubmenu)
        entriesReady = true
        let widest = 0
        const hasChildren = entries.some(entry => entry.hasChildren)
        for (const entry of entries) {
            if (!entry.separator)
                widest = Math.max(widest, rowWidth(Math.ceil(measure.advanceWidth(entry.command.text)),
                                                   hasChildren, 20))
        }
        measuredWidth = Math.max(114, widest)
    }
    function createRow(entry) {
        return entry.separator
            ? separatorComponent.createObject(menu.contentItem)
            : choiceComponent.createObject(menu.contentItem, {command: entry.command})
    }
    function createSubmenu(entry) {
        return MenuFactory.createActionMenu(menu, {
            controlFont: controlFont,
            containingPopup: containingPopup,
            title: entry.command ? entry.command.text : "",
            accessibleTitle: entry.command ? entry.command.text : "",
            pendingEntries: entry.children
        })
    }
    function triggerCommand(command) {
        const container = containingPopup
        // Release the popup grab before a command can open a modal window.
        dismiss()
        if (container)
            container.close()
        command.trigger()
    }

    onAboutToShow: ensureEntries()
    onCurrentIndexChanged: {
        const item = currentIndex >= 0 ? itemAt(currentIndex) : null
        if (item && item.subMenu && typeof item.subMenu.ensureEntries === "function")
            item.subMenu.ensureEntries()
    }

    delegate: QuickMenuChoice {
        menuFont: menu.controlFont
        leftPadding: subMenu?.glyph ? 32 : 28
        glyph: subMenu?.glyph ?? ""
    }
    Component {
        id: separatorComponent
        MenuDivider {}
    }
    Component {
        id: choiceComponent
        QuickMenuChoice {
            required property var command
            objectName: "quickMenuAction"
            menuFont: menu.controlFont
            leftPadding: 28
            text: command ? command.text : ""
            enabled: command && command.enabled
            marked: command && command.checked
            Accessible.checkable: command && command.checkable
            Accessible.checked: marked
            onTriggered: if (command) menu.triggerCommand(command)
        }
    }
}
