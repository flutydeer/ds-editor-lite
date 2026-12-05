pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQml.Models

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
    contentWidth: buttons.implicitWidth
    contentHeight: buttons.implicitHeight
    contentItem: RowLayout {
        id: buttons
        spacing: bar.spacing
        Repeater { model: bar.contentModel }
    }

    function addCommand(label: string, commandId: int, role: int, accent: bool) {
        const item = command.createObject(bar, { text: label, commandId: commandId,
                                                 commandRole: role, accented: accent })
        addItem(item)
        if (count === 1)
            defaultButton = item
    }
    function preferredWidth(): real {
        ensurePolished()
        buttons.ensurePolished()
        return leftPadding + buttons.implicitWidth + rightPadding
    }
    function prepareForShow() {
        ensurePolished()
        buttons.ensurePolished()
        if (defaultButton)
            defaultButton.forceActiveFocus(Qt.OtherFocusReason)
    }
    Component {
        id: command
        ThemedTextButton {
            required property int commandId
            required property int commandRole
            readonly property int position: ObjectModel.index
            readonly property bool separateDestructive: bar.buttonLayout === Basic.DialogButtonBox.MacLayout
                && commandRole === Basic.DialogButtonBox.DestructiveRole
            Layout.leftMargin: separateDestructive && position > 0
                && bar.itemAt(position - 1)?.commandRole !== commandRole ? 28 : 0
            Layout.rightMargin: separateDestructive && (position + 1 >= bar.count
                || bar.itemAt(position + 1)?.commandRole !== commandRole) ? 28 : 0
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
