pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Theme

Basic.TextArea {
    id: area
    required property Basic.ScrollView scrollView
    readonly property alias editContext: context
    selectByMouse: true
    textFormat: TextEdit.PlainText
    wrapMode: TextEdit.Wrap
    color: Theme.textPrimary
    selectionColor: Theme.selectionTextFill
    selectedTextColor: Theme.selectionText
    background: null
    TextEditContext { id: context; editor: area }

    // A long document keeps its size when the viewport grows. The TextArea
    // clip node still needs the new viewport bounds even without a text edit.
    Connections {
        target: area.scrollView.contentItem
        function onWidthChanged() { area.update() }
        function onHeightChanged() { area.update() }
    }
}
