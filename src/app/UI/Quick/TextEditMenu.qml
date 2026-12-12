pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Menu {
    id: menu
    required property Item editor
    required property TextContextTarget commandTarget
    property var step: null
    property bool commandSelected: false
    readonly property bool hasSelection: !!editor.selectedText
    readonly property bool canCopy: hasSelection && (editor.echoMode === undefined || editor.echoMode === TextInput.Normal)
    readonly property bool editable: !editor.readOnly
    readonly property bool canStep: editable && step !== null
    objectName: editor.objectName + "EditMenu"
    popupType: Qt.platform.pluginName === "wayland" ? Basic.Popup.Item : Basic.Popup.Window
    font: editor.font
    padding: 6
    onAboutToShow: commandSelected = false
    implicitWidth: {
        let widest = 114
        for (let index = 0; index < count; ++index)
            widest = Math.max(widest, itemAt(index).implicitWidth)
        return widest + leftPadding + rightPadding
    }
    background: PopupSurface {
        popup: menu
        color: Theme.surfacePopup
        outline: Theme.controlBorderDefault
    }
    component Entry: QuickMenuChoice {
        id: entry
        required property string label
        property string shortcutText
        property bool offered: true
        visible: offered
        height: offered ? implicitHeight : 0
        text: label.replace(/&([^&])/g, "$1")
        menuFont: menu.font
        implicitWidth: offered ? Math.max(114, actionLabel.implicitWidth + 44
                                          + (shortcutText ? shortcut.implicitWidth + 24 : 0)) : 0
        contentItem: Item {
            implicitHeight: actionLabel.implicitHeight
            Text {
                id: actionLabel
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: entry.text
                font: entry.font
                color: entry.ink
                renderType: Text.NativeRendering
            }
            Text {
                id: shortcut
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: 6
                text: entry.shortcutText
                font: entry.font
                color: entry.enabled ? Theme.textSecondary : Theme.controlForegroundDisabled
                renderType: Text.NativeRendering
            }
        }
        Connections {
            target: entry
            function onTriggered() { menu.commandSelected = true }
        }
    }
    component Divider: Basic.MenuSeparator {
        property bool offered: true
        visible: offered
        height: offered ? implicitHeight : 0
        topPadding: 3
        bottomPadding: 3
        leftPadding: 6
        rightPadding: 6
        contentItem: Rectangle { implicitHeight: 1; color: Theme.borderSubtle }
    }
    Entry {
        label: qsTranslate("QLineEdit", "&Undo")
        glyph: "arrow_undo_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Undo)
        offered: menu.editable
        enabled: menu.editable && menu.editor.canUndo
        onTriggered: menu.editor.undo()
    }
    Entry {
        label: qsTranslate("QLineEdit", "&Redo")
        glyph: "arrow_redo_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Redo)
        offered: menu.editable
        enabled: menu.editable && menu.editor.canRedo
        onTriggered: menu.editor.redo()
    }
    Divider { offered: menu.editable }
    Entry {
        label: qsTranslate("QLineEdit", "Cu&t")
        glyph: "cut_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Cut)
        offered: menu.editable
        enabled: menu.editable && menu.canCopy
        onTriggered: menu.editor.cut()
    }
    Entry {
        label: qsTranslate("QLineEdit", "&Copy")
        glyph: "copy_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Copy)
        enabled: menu.canCopy
        onTriggered: menu.editor.copy()
    }
    Entry {
        label: qsTranslate("QLineEdit", "&Paste")
        glyph: "clipboard_paste_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Paste)
        offered: menu.editable
        enabled: menu.editable && menu.editor.canPaste
        onTriggered: menu.editor.paste()
    }
    Entry {
        label: qsTranslate("QLineEdit", "Delete")
        glyph: "delete_16_regular"
        offered: menu.editable
        enabled: menu.editable && menu.hasSelection
        onTriggered: menu.editor.remove(menu.editor.selectionStart, menu.editor.selectionEnd)
    }
    Divider {}
    Entry {
        label: qsTranslate("QLineEdit", "Select All")
        glyph: "select_all_on_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.SelectAll)
        enabled: menu.editor.length > 0 && menu.editor.selectionEnd - menu.editor.selectionStart !== menu.editor.length
        onTriggered: menu.editor.selectAll()
    }
    Divider { offered: menu.canStep }
    Entry {
        label: qsTranslate("SVS::ExpressionSpinBox", "Step Up")
        glyph: "chevron_up_16_regular"
        offered: menu.canStep
        enabled: menu.canStep
        onTriggered: menu.step(1)
    }
    Entry {
        label: qsTranslate("SVS::ExpressionSpinBox", "Step Down")
        glyph: "chevron_down_16_regular"
        offered: menu.canStep
        enabled: menu.canStep
        onTriggered: menu.step(-1)
    }
}
