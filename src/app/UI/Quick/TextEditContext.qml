pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

TextContextTarget {
    id: context
    required property Item editor
    target: editor
    property var step: null
    property TextEditMenu editMenu: null
    property bool opening: false
    property bool closing: false
    property Window popupWindow: null
    readonly property bool visible: opening || closing || !!editMenu?.visible
    // A popup window can take focus on hover, before a menu command is chosen.
    readonly property Binding preserveSelection: Binding {
        target: context.editor
        property: "persistentSelection"
        when: context.visible
        value: true
    }
    signal focusLost()

    function ownsFocus(): bool {
        return visible || popupHasFocus(popupWindow)
    }

    function popupAt(position: point) {
        if (visible || !editor.visible || !editor.enabled || !editor.Window.window)
            return
        editor.forceActiveFocus(Qt.MouseFocusReason)
        if (!editMenu)
            editMenu = menuComponent.createObject(editor)
        opening = true
        editMenu.openAt(editor, position)
        opening = false
    }

    function close(): bool {
        if (!visible)
            return false
        if (!closing)
            editMenu.close()
        return true
    }

    function notifyFocusLoss() {
        if (opening || editMenu?.visible)
            return
        const restored = editor && restoreEditorFocus(popupWindow, editMenu.commandSelected)
        closing = false
        if (editor && !restored && !editor.activeFocus) {
            if (!editor.persistentSelection)
                editor.deselect()
            focusLost()
        }
    }

    onRequested: position => popupAt(position)

    property Component menuComponent: Component {
        TextEditMenu {
            editor: context.editor
            commandTarget: context
            step: context.step
            onOpened: context.popupWindow = contentItem.Window.window
            onAboutToHide: context.closing = true
            onClosed: Qt.callLater(context.notifyFocusLoss)
        }
    }
}
