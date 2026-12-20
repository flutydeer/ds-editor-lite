pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

FocusScope {
    id: readout
    required property QtObject controller
    required property font labelFont
    required property font inputFont
    required property string caption
    readonly property alias text: label.text
    property bool leadingCap: false
    property bool trailingCap: false
    readonly property bool editing: controller.editing
    readonly property color fill: Theme.surfaceRaised
    implicitWidth: Math.ceil(label.implicitWidth) + 24
    implicitHeight: UiMetrics.controlHeight
    activeFocusOnTab: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: caption
    Accessible.description: controller.text
    Accessible.onPressAction: controller.press(readout, true)

    function edit() {
        controller.beginEditing(readout, inputFont, caption, leadingCap, trailingCap)
    }
    Keys.onReturnPressed: edit()
    Keys.onEnterPressed: edit()
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_F2) {
            edit()
            event.accepted = true
        } else if (event.key === Qt.Key_Down && event.modifiers & Qt.AltModifier) {
            controller.press(readout, true)
            event.accepted = true
        }
    }
    ControlSurface {
        anchors.fill: parent
        fill: readout.fill
        radius: readout.leadingCap ? 4 : 0
        topRightRadius: readout.trailingCap ? 4 : 0
        bottomRightRadius: topRightRadius
        focusColor: readout.activeFocus && !readout.editing && Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast
                    ? Theme.accentDefault : "transparent"
    }
    ThemedLabel {
        id: label
        anchors.centerIn: parent
        anchors.alignWhenCentered: false
        elide: Text.ElideNone
        text: readout.controller.text
        visible: !readout.editing
        font: readout.labelFont
        color: Theme.textPrimary
    }
    TapHandler {
        enabled: !readout.editing
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        gesturePolicy: TapHandler.WithinBounds
        onPressedChanged: if (pressed)
            readout.controller.press(readout, !!(point.pressedButtons & Qt.RightButton))
        onDoubleTapped: (point, button) => {
            if (button !== Qt.RightButton) readout.edit()
        }
    }
}
