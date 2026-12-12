import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    required property QtObject controller
    property bool navigationEnabled: false
    readonly property bool menuVisible: visible && context.visible
    onMenuVisibleChanged: controller.menuVisibilityChanged(menuVisible)

    Connections {
        target: field.controller
        function onEditingStarted(value, editFont, style, navigate) {
            field.font = editFont
            field.horizontalAlignment = style.alignment || undefined
            field.Accessible.name = style.accessibleName
            field.leftPadding = field.rightPadding = style.fieldPadding
            field.topPadding = style.fullBorder ? 1 : 0
            field.navigationEnabled = navigate
            field.text = value
            field.visible = true
            field.forceActiveFocus(Qt.OtherFocusReason)
            field.selectAll()
        }
        function onContextMenuRequested(position) { context.popupAt(position) }
    }

    TextEditContext { id: context; editor: field }

    objectName: "inlineEditTextField"
    visible: false
    z: 1
    padding: 0
    bottomPadding: 1
    color: "transparent"
    selectionColor: "transparent"
    selectedTextColor: "transparent"
    background: null
    cursorDelegate: Item {}
    verticalAlignment: TextInput.AlignVCenter
    renderType: Text.NativeRendering
    selectByMouse: true
    function syncInput() {
        controller.updateInput(text, preeditText, cursorPosition, selectionStart, selectionEnd)
    }
    onTextChanged: syncInput()
    onPreeditTextChanged: syncInput()
    onCursorPositionChanged: syncInput()
    onSelectionStartChanged: syncInput()
    onSelectionEndChanged: syncInput()
    onAccepted: controller.submit()
    Keys.onShortcutOverride: function(event) {
        if (!inputMethodComposing && (event.key === Qt.Key_Escape ||
            (navigationEnabled && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab))))
            event.accepted = true
    }
    Keys.onPressed: function(event) {
        if (inputMethodComposing)
            return
        if (event.key === Qt.Key_Escape) {
            event.accepted = true
            controller.cancel()
        } else if (navigationEnabled && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)) {
            event.accepted = true
            controller.navigate(event.key === Qt.Key_Backtab ||
                                (event.modifiers & Qt.ShiftModifier) !== 0)
        }
    }
}
