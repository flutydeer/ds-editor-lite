pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/lite/gui/QtCatalog.js" as QtCatalog

ThemedMenu {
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
    onAboutToShow: commandSelected = false
    component Entry: QuickMenuChoice {
        id: entry
        required property string label
        property string shortcutText
        property bool offered: true
        visible: offered
        height: offered ? implicitHeight : 0
        text: ControlStyle.mnemonicText(label)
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
                textFormat: Text.PlainText
                font: entry.font
                color: entry.ink
            }
            Text {
                id: shortcut
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: 6
                text: entry.shortcutText
                font: entry.font
                color: entry.enabled ? Theme.textSecondary : Theme.controlForegroundDisabled
            }
        }
        Connections {
            target: entry
            function onTriggered() { menu.commandSelected = true }
        }
    }
    component Divider: MenuDivider {
        property bool offered: true
        visible: offered
        height: offered ? implicitHeight : 0
        verticalPadding: 3
        horizontalPadding: 6
    }
    Entry {
        label: QtCatalog.lineEdit("&Undo")
        glyph: "arrow_undo_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Undo)
        offered: menu.editable
        enabled: menu.editable && menu.editor.canUndo
        onTriggered: menu.editor.undo()
    }
    Entry {
        label: QtCatalog.lineEdit("&Redo")
        glyph: "arrow_redo_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Redo)
        offered: menu.editable
        enabled: menu.editable && menu.editor.canRedo
        onTriggered: menu.editor.redo()
    }
    Divider { offered: menu.editable }
    Entry {
        label: QtCatalog.lineEdit("Cu&t")
        glyph: "cut_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Cut)
        offered: menu.editable
        enabled: menu.editable && menu.canCopy
        onTriggered: menu.editor.cut()
    }
    Entry {
        label: QtCatalog.lineEdit("&Copy")
        glyph: "copy_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Copy)
        enabled: menu.canCopy
        onTriggered: menu.editor.copy()
    }
    Entry {
        label: QtCatalog.lineEdit("&Paste")
        glyph: "clipboard_paste_16_regular"
        shortcutText: menu.commandTarget.shortcut(StandardKey.Paste)
        offered: menu.editable
        enabled: menu.editable && menu.editor.canPaste
        onTriggered: menu.editor.paste()
    }
    Entry {
        label: QtCatalog.lineEdit("Delete")
        glyph: "delete_16_regular"
        offered: menu.editable
        enabled: menu.editable && menu.hasSelection
        onTriggered: menu.editor.remove(menu.editor.selectionStart, menu.editor.selectionEnd)
    }
    Divider {}
    Entry {
        label: QtCatalog.lineEdit("Select All")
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
