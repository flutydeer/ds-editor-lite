pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQml.Models

Basic.DialogButtonBox {
    id: bar
    required property var colors
    required property font controlFont
    required property Item originRoot
    required property point rootOrigin
    property var formCommands: []
    property Item preferredButton: null
    signal chosen(int commandId)

    objectName: "DialogButtonBox"
    visible: count > 0
    height: visible ? 52 : 0
    spacing: 12
    padding: 12
    alignment: Qt.AlignRight | Qt.AlignVCenter
    // Keep the GNOME button order across Linux desktop environments.
    buttonLayout: Qt.platform.os === "osx" ? Basic.DialogButtonBox.MacLayout
                : Qt.platform.os === "linux" ? Basic.DialogButtonBox.GnomeLayout
                                           : Basic.DialogButtonBox.WinLayout
    background: Rectangle { color: bar.colors["overlay.scrim"] }
    contentWidth: buttons.implicitWidth
    contentHeight: buttons.implicitHeight
    contentItem: RowLayout {
        id: buttons
        spacing: bar.spacing
        Repeater { model: bar.contentModel }
    }

    function addCommand(label: string, commandId: int, role: int, accent: bool): Item {
        const item = command.createObject(bar, { text: label, commandId: commandId,
                                                 commandRole: role, accented: accent })
        addItem(item)
        if (count === 1)
            preferredButton = item
        return item
    }
    function replaceCommands(definitions: var, defaultId: int) {
        const sameOrder = definitions.length === formCommands.length && definitions.every((entry, i) =>
            entry.id === formCommands[i].commandId && entry.role === formCommands[i].commandRole)
        if (!sameOrder) {
            while (count > 0)
                removeItem(itemAt(count - 1))
            const items = []
            for (const entry of definitions)
                items.push(addCommand(entry.text, entry.id, entry.role, entry.accent))
            formCommands = items
        }
        for (let i = 0; i < definitions.length; ++i) {
            const entry = definitions[i]
            const item = formCommands[i]
            item.text = entry.text
            item.enabled = entry.enabled
            item.accented = entry.accent
            item.hint = entry.toolTip
        }
        // Setting DialogButtonBox.defaultButton removes and deletes the previous button.
        preferredButton = formCommands.find(item => item.commandId === defaultId) ?? null
    }
    function preferredWidth(): real {
        ensurePolished()
        buttons.ensurePolished()
        return leftPadding + buttons.implicitWidth + rightPadding
    }
    function prepareForShow() {
        ensurePolished()
        buttons.ensurePolished()
        if (preferredButton)
            preferredButton.forceActiveFocus(Qt.OtherFocusReason)
    }
    Component {
        id: command
        ThemedTextButton {
            id: commandButton
            required property int commandId
            required property int commandRole
            property string hint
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
            HoverHandler { id: hintPointer; enabled: commandButton.hint.length > 0 }
            Loader {
                active: commandButton.hint.length > 0
                sourceComponent: ScreenToolTip {
                    parent: commandButton
                    colors: bar.colors
                    text: commandButton.hint
                    pointerPosition: hintPointer.point.position
                    visible: commandButton.enabled && hintPointer.hovered
                }
            }
            onClicked: bar.chosen(commandId)
        }
    }
}
