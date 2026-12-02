import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    signal cancelRequested()
    signal navigateRequested(bool backwards)
    signal editedText(string value)
    property bool navigationEnabled: false
    property real fieldPadding: 4
    property real cornerRadius: 2
    property bool fullBorder: false
    property color fillColor
    property color underlineColor
    readonly property bool menuVisible: ContextMenu.menu.visible
    function popupAt(position) {
        if (!menuVisible)
            field.ContextMenu.menu.popup(position)
    }

    objectName: "inlineEditTextField"
    visible: false
    z: 1
    padding: 0
    leftPadding: fieldPadding
    rightPadding: fieldPadding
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

    background: Rectangle {
        radius: field.cornerRadius
        color: field.fillColor
        border.width: field.fullBorder ? 1 : 0
        border.color: field.underlineColor
        Rectangle {
            visible: !field.fullBorder
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: field.cornerRadius
            anchors.rightMargin: field.cornerRadius
            height: 1
            color: field.underlineColor
        }
    }
}
