pragma ComponentBehavior: Bound
import QtQuick

FocusScope {
    id: readout
    required property QtObject controller
    required property var colors
    required property font labelFont
    required property font inputFont
    required property string caption
    required property Item originRoot
    required property point rootOrigin
    readonly property alias text: label.text
    property bool leadingCap: false
    property bool trailingCap: false
    readonly property bool editing: controller.editing
    readonly property color fill: colors["surface.raised"]
    implicitWidth: label.implicitWidth + 24
    implicitHeight: 28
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
    ScreenControlShape {
        anchors.fill: parent
        fill: readout.fill
        radius: readout.leadingCap ? 4 : 0
        rightRadius: readout.trailingCap ? 4 : 0
        focusColor: readout.activeFocus && !readout.editing && Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast
                    ? readout.colors["accent.default"] : "transparent"
        originRoot: readout.originRoot
        rootOrigin: readout.rootOrigin
    }
    ScreenLabel {
        id: label
        // Keep room for the native glyph's antialiased edge at fractional scales.
        anchors.fill: parent
        anchors.leftMargin: 11
        anchors.rightMargin: 11
        text: readout.controller.text
        visible: !readout.editing
        font: readout.labelFont
        horizontalAlignment: Qt.AlignHCenter
        color: readout.colors["text.primary"]
        backgroundColor: readout.fill
        translucentSurface: readout.fill.a < 1
        originRoot: readout.originRoot
        rootOrigin: readout.rootOrigin
    }
    MouseArea {
        anchors.fill: parent
        enabled: !readout.editing
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: mouse => readout.controller.press(readout, mouse.button === Qt.RightButton)
        onDoubleClicked: mouse => {
            if (mouse.button === Qt.LeftButton) readout.edit()
        }
    }
}
