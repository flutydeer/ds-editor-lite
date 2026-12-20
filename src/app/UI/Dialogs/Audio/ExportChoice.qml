pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import ".."

ThemedChoice {
    id: choice
    required property Item form
    property bool acceptsText: false
    property string inputText
    property var inputValidator: null
    property alias editor: edit
    signal textCommitted(string value, bool finished)
    font: form.controlFont
    implicitWidth: form.editor.choiceWidth(model, acceptsText, font)
    popupType: Basic.Popup.Item
    maximumPopupHeight: Math.max(120, (choice.Window.contentItem?.height ?? 0) - height - 24)
    displayText: acceptsText ? "" : currentText
    Basic.TextField {
        id: edit
        visible: choice.acceptsText
        x: 8
        width: Math.max(0, parent.width - 32)
        height: parent.height
        verticalAlignment: Text.AlignVCenter
        leftPadding: 2
        rightPadding: 0
        topPadding: 0
        bottomPadding: 0
        font: choice.font
        color: choice.foreground
        selectionColor: Theme.selectionTextFill
        selectedTextColor: Theme.selectionText
        text: choice.inputText
        validator: choice.inputValidator
        selectByMouse: true
        background: null
        onTextEdited: choice.textCommitted(text, false)
        onEditingFinished: if (!editContext.ownsFocus()) choice.textCommitted(text, true)
        TextEditContext {
            id: editContext
            editor: edit
            onFocusLost: choice.textCommitted(edit.text, true)
        }
        onActiveFocusChanged: if (activeFocus) choice.form.reveal(choice)
    }
    onActiveFocusChanged: if (activeFocus) form.reveal(choice)
    Keys.onPressed: event => {
        if (popup.visible || event.modifiers !== Qt.NoModifier)
            return
        let step = 0
        if (event.key === Qt.Key_Up) step = -1
        if (event.key === Qt.Key_Down) step = 1
        if (!step && event.key !== Qt.Key_Home && event.key !== Qt.Key_End)
            return
        let next = step ? currentIndex + step : (event.key === Qt.Key_Home ? 0 : count - 1)
        if (next === excludedIndex) next += step
        if (next >= 0 && next < count) activated(next)
        event.accepted = true
    }
}
