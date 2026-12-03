pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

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
    property bool editing: false
    readonly property color fill: colors["surface.raised"]
    implicitWidth: label.implicitWidth + 24
    implicitHeight: 28
    activeFocusOnTab: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: caption
    Accessible.description: controller.text
    Accessible.onPressAction: controller.press(readout, true)

    function edit() {
        if (editing) return
        controller.beginEditing(readout)
        input.text = controller.text
        editing = true
        input.forceActiveFocus(Qt.MouseFocusReason)
        input.selectAll()
    }
    function finish(submit: bool) {
        if (!editing) return
        editing = false
        controller.endEditing(input.text, submit)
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
    Connections {
        target: readout.controller
        function onFinishRequested() {
            if (!input.Basic.ContextMenu.menu.visible)
                readout.finish(true)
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
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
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
    ThemedTextField {
        id: input
        objectName: readout.objectName + "Input"
        visible: readout.editing
        anchors.fill: parent
        leftPadding: 14
        rightPadding: 14
        bottomPadding: 1
        horizontalAlignment: TextInput.AlignHCenter
        Accessible.name: readout.caption
        font: readout.inputFont
        colors: readout.colors
        originRoot: readout.originRoot
        rootOrigin: readout.rootOrigin
        onAccepted: readout.finish(true)
        onActiveFocusChanged: {
            if (!activeFocus && readout.editing && focusReason !== Qt.ActiveWindowFocusReason &&
                    focusReason !== Qt.PopupFocusReason && !Basic.ContextMenu.menu.visible)
                readout.finish(true)
        }
        Keys.onEscapePressed: readout.finish(false)
        background: ScreenControlShape {
            fill: readout.colors["surface.input"]
            radius: readout.leadingCap ? 4 : 0
            rightRadius: readout.trailingCap ? 4 : 0
            originRoot: readout.originRoot
            rootOrigin: readout.rootOrigin
            Rectangle {
                x: readout.leadingCap ? 2 : 0
                y: parent.height - 1
                width: parent.width - x - (readout.trailingCap ? 2 : 0)
                height: 1
                color: readout.colors["control.border.focus"]
            }
        }
    }
}
