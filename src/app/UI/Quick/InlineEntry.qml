pragma ComponentBehavior: Bound
import QtQuick

ThemedTextField {
    id: field
    required property Item focusOwner
    property bool editing: false
    property bool modified: false
    signal submitted(string value, bool changed)
    signal discarded()
    visible: editing

    function begin(value: string) {
        text = value
        modified = false
        editing = true
        forceActiveFocus()
        selectAll()
    }
    function finish(commit: bool, restoreFocus: bool) {
        if (!editing) return
        const owner = focusOwner
        editing = false
        if (commit) submitted(text, modified)
        else discarded()
        if (restoreFocus && owner) owner.forceActiveFocus()
    }
    function dismiss() {
        if (!editContext.close())
            finish(false, true)
    }

    onTextEdited: modified = true
    onAccepted: finish(true, true)
    Keys.onPressed: event => {
        if (inputMethodComposing) return
        if (event.key === Qt.Key_Escape)
            dismiss()
        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
            finish(true, true)
        else
            return
        event.accepted = true
    }
    onActiveFocusChanged: if (!activeFocus && !editContext.ownsFocus()) finish(true, false)
    Connections {
        target: field.editContext
        function onFocusLost() { field.finish(true, false) }
    }
}
