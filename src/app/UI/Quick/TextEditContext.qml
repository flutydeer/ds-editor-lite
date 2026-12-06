pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

TextContextTarget {
    id: context
    property var step: null
    property TextEditMenu editMenu: null
    property bool opening: false
    property Window popupWindow: null
    readonly property bool visible: opening || !!editMenu?.visible
    signal focusLost()

    function popupAt(position: point) {
        if (visible || !editor.visible || !editor.enabled || !editor.Window.window)
            return
        editor.forceActiveFocus(Qt.MouseFocusReason)
        if (!editMenu)
            editMenu = menuComponent.createObject(editor)
        opening = true
        editMenu.popup(editor, position)
        opening = false
    }

    function close(): bool {
        if (!visible)
            return false
        editMenu.close()
        return true
    }

    function notifyFocusLoss() {
        if (!editor || visible)
            return
        if (!restoreEditorFocus(popupWindow, editMenu.commandSelected) && !editor.activeFocus)
            focusLost()
    }

    onRequested: position => popupAt(position)

    property Component menuComponent: Component {
        TextEditMenu {
            editor: context.editor
            colors: context.colors
            shortcuts: context.shortcuts
            step: context.step
            onOpened: context.popupWindow = contentItem.Window.window
            onClosed: Qt.callLater(context.notifyFocusLoss)
        }
    }
}
