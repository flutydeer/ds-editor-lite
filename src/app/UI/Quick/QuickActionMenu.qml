pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Menu {
    id: menu
    required property var colors
    required property font controlFont
    property string accessibleTitle
    property real measuredWidth: 114
    FontMetrics { id: measure; font: menu.controlFont }
    width: measuredWidth + leftPadding + rightPadding
    popupType: Basic.Popup.Window
    padding: 6
    font: controlFont
    background: Rectangle {
        color: menu.colors["surface.popup"]
        border.color: menu.colors["control.border.default"]
    }

    function setEntries(entries) {
        while (count > 0) {
            const old = itemAt(count - 1)
            if (old.subMenu) {
                const nested = old.subMenu
                removeMenu(nested)
            } else {
                removeItem(old)
            }
        }
        let widest = 114
        for (const entry of entries) {
            const action = entry.command
            if (!action.separator)
                widest = Math.max(widest, Math.ceil(measure.advanceWidth(action.text)) + (entry.children !== undefined ? 58 : 44))
            if (entry.children !== undefined) {
                const factory = Qt.createComponent("QuickActionMenu.qml")
                const nested = factory.createObject(menu, {colors: colors, controlFont: controlFont,
                                                           title: action.text, accessibleTitle: action.text})
                if (nested) {
                    nested.setEntries(entry.children)
                    addMenu(nested)
                }
            } else if (action.separator) {
                addItem(separatorComponent.createObject(menu.contentItem))
            } else {
                addItem(choiceComponent.createObject(menu.contentItem, {command: action}))
            }
        }
        measuredWidth = widest
    }

    delegate: QuickMenuChoice {
        colors: menu.colors
        menuFont: menu.controlFont
    }
    Component {
        id: separatorComponent
        Basic.MenuSeparator {
            topPadding: 3
            bottomPadding: 3
            contentItem: Rectangle { implicitHeight: 1; color: menu.colors["border.subtle"] }
        }
    }
    Component {
        id: choiceComponent
        QuickMenuChoice {
            required property var command
            objectName: "quickMenuAction"
            colors: menu.colors
            menuFont: menu.controlFont
            text: command ? command.text : ""
            enabled: command && command.enabled
            marked: command && command.checked
            Accessible.checkable: command && command.checkable
            Accessible.checked: marked
            onTriggered: if (command) command.trigger()
        }
    }
}
