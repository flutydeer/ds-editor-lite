pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "MenuContents.js" as MenuContents

ThemedMenu {
    id: menu
    required property font controlFont
    property string accessibleTitle
    property Basic.Popup containingPopup
    property real measuredWidth: 114
    FontMetrics { id: measure; font: menu.controlFont }
    implicitWidth: measuredWidth + leftPadding + rightPadding
    font: controlFont

    function rowWidth(textWidth: real, hasChildren: bool, indicatorWidth: real): real {
        return 12 + (hasChildren ? 36 : 6) + Math.max(96, indicatorWidth + textWidth)
    }
    function entryKind(entry) {
        return entry.separator ? 0 : entry.hasChildren ? 2 : 1
    }
    function itemKind(item) {
        if ("command" in item)
            return 1
        return item.subMenu ? 2 : 0
    }
    function updateEntries(entries) {
        if (menu.count !== entries.length)
            return false
        for (let i = 0; i < entries.length; ++i) {
            if (entryKind(entries[i]) !== itemKind(menu.itemAt(i)))
                return false
        }
        entries.forEach((entry, index) => {
            if (entry.separator)
                return
            const item = menu.itemAt(index)
            if (entry.hasChildren) {
                const nested = item.subMenu
                nested.title = entry.command.text
                nested.accessibleTitle = entry.command.text
                nested.setEntries(entry.children)
            } else {
                item.command = entry.command
            }
        })
        return true
    }
    function setEntries(entries) {
        if (!updateEntries(entries))
            MenuContents.replace(menu, entries, createRow, createSubmenu)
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
        const factory = Qt.createComponent("QuickActionMenu.qml")
        const nested = factory.createObject(menu, {controlFont: controlFont,
                                                   containingPopup: containingPopup,
                                                   title: entry.command.text, accessibleTitle: entry.command.text})
        if (nested)
            nested.setEntries(entry.children)
        return nested
    }
    function triggerCommand(command) {
        const container = containingPopup
        // Release the popup grab before a command can open a modal window.
        dismiss()
        if (container)
            container.close()
        command.trigger()
    }

    delegate: QuickMenuChoice {
        menuFont: menu.controlFont
        leftPadding: subMenu?.glyph ? 32 : 28
        glyph: subMenu?.glyph ?? ""
        // Cascading entries use hover input to open their child windows.
        hoverEnabled: true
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
