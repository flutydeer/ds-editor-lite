import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    signal cancelRequested()
    signal navigateRequested(bool backwards)
    signal editedText(string value)
    property bool navigationEnabled: false
    property real fieldPadding: 4
    property bool fullBorder: false
    property string fieldName
    // The Controls menu is deferred until the field joins a window.
    readonly property bool menuVisible: visible && ContextMenu.menu.visible
    function popupAt(position) {
        if (!menuVisible)
            field.ContextMenu.menu.popup(field, position)
    }

    objectName: "inlineEditTextField"
    visible: false
    z: 1
    padding: 0
    leftPadding: fieldPadding
    rightPadding: fieldPadding
    topPadding: fullBorder ? 1 : 0
    bottomPadding: 1
    Accessible.name: fieldName
    color: "transparent"
    selectionColor: "transparent"
    selectedTextColor: "transparent"
    background: null
    cursorDelegate: Item {}
    verticalAlignment: TextInput.AlignVCenter
    renderType: Text.NativeRendering
    selectByMouse: true
    onTextChanged: editedText(text)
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
            cancelRequested()
        } else if (navigationEnabled && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)) {
            event.accepted = true
            navigateRequested(event.key === Qt.Key_Backtab || (event.modifiers & Qt.ShiftModifier) !== 0)
        }
    }

    TapHandler {
        id: touchMenu
        acceptedDevices: PointerDevice.TouchScreen
        property bool pending: false
        onLongPressed: pending = true
        onCanceled: pending = false
        onPressedChanged: {
            if (!pressed && pending) {
                pending = false
                field.popupAt(point.position)
            }
        }
    }

}
