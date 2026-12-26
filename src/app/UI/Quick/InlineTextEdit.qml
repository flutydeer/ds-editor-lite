import QtQuick
import DsEditor.Theme

ThemedTextField {
    id: field
    required property QtObject controller
    property bool navigationEnabled: false
    readonly property bool menuVisible: visible && editContext.visible
    onMenuVisibleChanged: controller.menuVisibilityChanged(menuVisible)
    onEditingFocusChanged: if (visible && !editingFocus) Qt.callLater(submitIfUnfocused)

    // Allow the field's own context menu to return focus before committing.
    function submitIfUnfocused() {
        if (visible && !activeFocus && !editContext.ownsFocus())
            controller.submit()
    }

    Connections {
        target: field.controller
        function onEditingStarted(value, editFont, style, navigate) {
            field.font = editFont
            field.horizontalAlignment = style.alignment || undefined
            field.Accessible.name = style.accessibleName
            field.leftPadding = field.rightPadding = style.fieldPadding
            field.topPadding = style.fullBorder ? 1 : 0
            frame.radius = style.radius
            frame.rightRadius = style.rightRadius < 0 ? style.radius : style.rightRadius
            frame.outlined = style.fullBorder
            frame.sunken = style.sunken
            field.navigationEnabled = navigate
            field.text = value
            field.visible = true
            field.forceActiveFocus(Qt.OtherFocusReason)
            field.selectAll()
        }
        function onContextMenuRequested(position) { field.editContext.popupAt(position) }
    }

    objectName: "inlineEditTextField"
    visible: false
    z: 1
    padding: 0
    bottomPadding: 1
    verticalAlignment: TextInput.AlignVCenter
    background: FieldBackground {
        id: frame
        property bool outlined: false
        property bool sunken: false
        fill: sunken && Theme.light ? Theme.surfaceSunken : Theme.surfaceInput
        editing: true
        stroke: outlined ? Theme.controlBorderDefault : "transparent"
    }
    onTextChanged: controller.updateInput(text)
    onAccepted: controller.submit()
    // Let the TextField handle typing and accepted() before these handlers consume keys.
    Keys.priority: Keys.AfterItem
    Keys.onShortcutOverride: function(event) {
        if (!inputMethodComposing && (event.key === Qt.Key_Escape ||
            (navigationEnabled && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab))))
            event.accepted = true
    }
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            // TextField leaves Return ignored after accepted(); consume it so a
            // host Return handler cannot reopen the editor that just submitted.
            event.accepted = true
            return
        }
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
