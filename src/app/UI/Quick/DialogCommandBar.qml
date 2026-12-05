pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.DialogButtonBox {
    id: bar
    required property var colors
    required property font controlFont
    required property int platformLayout
    required property Item originRoot
    required property point rootOrigin
    signal chosen(int commandId)

    objectName: "DialogButtonBox"
    visible: count > 0
    height: visible ? 52 : 0
    spacing: 12
    padding: 12
    alignment: Qt.AlignRight | Qt.AlignVCenter
    buttonLayout: platformLayout
    background: Rectangle { color: bar.colors["overlay.scrim"] }

    function addCommand(label: string, commandId: int, role: int, accent: bool) {
        const item = command.createObject(bar, { text: label, commandId: commandId,
                                                 commandRole: role, accented: accent })
        addItem(item)
        if (count === 1)
            defaultButton = item
    }
    function prepareForShow() {
        ensurePolished()
        contentItem.forceLayout()
        if (defaultButton)
            defaultButton.forceActiveFocus(Qt.OtherFocusReason)
    }
    Component {
        id: command
        ThemedTextButton {
            required property int commandId
            required property int commandRole
            Basic.DialogButtonBox.buttonRole: commandRole
            implicitWidth: contentItem.implicitWidth + 24
            outlined: false
            font: bar.controlFont
            originRoot: bar.originRoot
            rootOrigin: bar.rootOrigin
            colors: bar.colors
            underlyingColor: Qt.tint(bar.colors["surface.window"], bar.colors["overlay.scrim"])
            underlay: fill
            onClicked: bar.chosen(commandId)
        }
    }
}
