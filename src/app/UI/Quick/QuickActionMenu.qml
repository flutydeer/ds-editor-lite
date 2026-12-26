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
    property var parentEntry: null
    property Component submenuFactory
    property bool prepared: false
    property real measuredWidth: 114
    property real heightLimit: Number.POSITIVE_INFINITY
    FontMetrics { id: measure; font: menu.controlFont }
    implicitWidth: measuredWidth + leftPadding + rightPadding
    implicitHeight: Math.min(heightLimit, implicitContentHeight + topPadding + bottomPadding)
    font: controlFont
    // The highlighted row must be in place before a click or a cascade uses its position.
    Component.onCompleted: contentItem.highlightMoveDuration = 0
    onAboutToShow: prepareChildren()
    onClosed: prepared = false
    onParentEntryChanged: prepared = false

    function prepareChildren() {
        if (!parentEntry || prepared)
            return
        setEntries(parentEntry.children())
        contentItem.forceLayout()
        prepared = true
    }

    function rowWidth(textWidth: real, hasChildren: bool, indicatorWidth: real): real {
        return 12 + (hasChildren ? 36 : 6) + Math.max(96, indicatorWidth + textWidth)
    }
    function setEntries(entries) {
        MenuContents.sync(menu, entries, createRow, createSubmenu, updateRow)
        let widest = 0
        const hasChildren = entries.some(entry => entry.hasChildren)
        for (const entry of entries) {
            if (!entry.separator && entry.command)
                widest = Math.max(widest, rowWidth(Math.ceil(measure.advanceWidth(entry.command.text)),
                                                   hasChildren, 20))
        }
        measuredWidth = Math.max(114, widest)
    }
    function updateRow(item, entry) {
        if (entry.hasChildren) {
            item.subMenu.parentEntry = entry
            item.subMenu.title = entry.command.text
            item.subMenu.accessibleTitle = entry.command.text
        } else if (!entry.separator) {
            item.command = entry.command
        }
    }
    function createRow(entry) {
        return entry.separator
            ? separatorComponent.createObject(menu.contentItem)
            : choiceComponent.createObject(menu.contentItem, {command: entry.command})
    }
    function createSubmenu() {
        if (!submenuFactory)
            submenuFactory = Qt.createComponent("QuickActionMenu.qml", menu)
        return submenuFactory.createObject(menu, {
            controlFont: Qt.binding(() => menu.controlFont),
            heightLimit: Qt.binding(() => menu.heightLimit),
            containingPopup: Qt.binding(() => menu.containingPopup)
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

    delegate: QuickMenuChoice {
        menuFont: menu.controlFont
        leftPadding: subMenu?.glyph ? 32 : 28
        glyph: subMenu?.glyph ?? ""
        // Cascading entries use hover input to open their child windows.
        hoverEnabled: true
        // Qt looks up the first enabled item before opening a submenu from the keyboard.
        onHighlightedChanged: {
            if (!subMenu?.parentEntry)
                return
            if (highlighted && !hovered)
                subMenu.prepareChildren()
            else if (!highlighted)
                subMenu.prepared = false
        }
        onPressed: if (subMenu?.parentEntry) subMenu.prepareChildren()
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
            enabled: !!command && command.enabled
            marked: !!command && command.checked
            Accessible.checkable: !!command && command.checkable
            Accessible.checked: marked
            onTriggered: if (command) menu.triggerCommand(command)
        }
    }
}
