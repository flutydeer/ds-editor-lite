pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Menu {
    id: menu
    required property TextInput editor
    required property var colors
    readonly property bool hasSelection: editor.selectedText.length > 0
    readonly property bool editable: !editor.readOnly
    objectName: editor.objectName + "EditMenu"
    // Keep focus in the editor window when the menu fits inside it.
    popupType: Qt.platform.pluginName === "wayland" || editor.Window.height >= implicitHeight + 12
               ? Basic.Popup.Item : Basic.Popup.Window
    font: editor.font
    padding: 6
    palette.mid: colors["control.fill.disabled"]
    implicitWidth: {
        let widest = 114
        for (let index = 0; index < count; ++index)
            widest = Math.max(widest, itemAt(index).implicitWidth)
        return widest + leftPadding + rightPadding
    }
    background: Rectangle {
        radius: 6
        color: menu.colors["surface.popup"]
        border.color: menu.colors["control.border.default"]
    }
    component Entry: QuickMenuChoice {
        required property string label
        text: label.replace(/&([^&])/g, "$1")
        colors: menu.colors
        menuFont: menu.font
    }
    Entry {
        label: qsTranslate("QLineEdit", "&Undo")
        glyph: "arrow_undo_16_regular"
        enabled: menu.editable && menu.editor.canUndo
        onTriggered: menu.editor.undo()
    }
    Entry {
        label: qsTranslate("QLineEdit", "&Redo")
        glyph: "arrow_redo_16_regular"
        enabled: menu.editable && menu.editor.canRedo
        onTriggered: menu.editor.redo()
    }
    Basic.MenuSeparator {}
    Entry {
        label: qsTranslate("QLineEdit", "Cu&t")
        glyph: "cut_16_regular"
        enabled: menu.editable && menu.hasSelection
        onTriggered: menu.editor.cut()
    }
    Entry {
        label: qsTranslate("QLineEdit", "&Copy")
        glyph: "copy_16_regular"
        enabled: menu.hasSelection
        onTriggered: menu.editor.copy()
    }
    Entry {
        label: qsTranslate("QLineEdit", "&Paste")
        glyph: "clipboard_paste_16_regular"
        enabled: menu.editable && menu.editor.canPaste
        onTriggered: menu.editor.paste()
    }
    Entry {
        label: qsTranslate("QLineEdit", "Delete")
        glyph: "delete_16_regular"
        enabled: menu.editable && menu.hasSelection
        onTriggered: menu.editor.remove(menu.editor.selectionStart, menu.editor.selectionEnd)
    }
    Entry {
        label: qsTranslate("QLineEdit", "Select All")
        glyph: "select_all_on_16_regular"
        enabled: menu.editor.length > 0 && menu.editor.selectedText.length !== menu.editor.length
        onTriggered: menu.editor.selectAll()
    }
}
