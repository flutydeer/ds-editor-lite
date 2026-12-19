pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQml.Models

Basic.DialogButtonBox {
    id: bar
    required property font controlFont
    required property var definitions
    property int defaultId: definitions[0]?.id ?? -1
    property var formCommands: []
    readonly property Item preferredButton: formCommands.find(item => item.commandId === defaultId) ?? null
    readonly property int topGap: count ? 12 : 0
    readonly property int reservedHeight: height + topGap
    readonly property int macLeadingCount: {
        if (buttonLayout !== Basic.DialogButtonBox.MacLayout)
            return 0
        let leadingCount = 0
        for (const item of contentModel.children) {
            if (item.leadingMacRole)
                ++leadingCount
        }
        return leadingCount
    }
    readonly property real naturalContentWidth: {
        if (macLeadingCount === 0)
            return buttons.implicitWidth
        let width = Math.max(0, count - 1) * spacing
        for (const item of contentModel.children)
            width += item.implicitWidth + item.beforeMargin + item.afterMargin
        return width
    }
    signal chosen(int commandId)

    objectName: "DialogButtonBox"
    visible: count > 0
    height: count ? 52 : 0
    spacing: UiMetrics.sectionSpacing
    padding: 12
    alignment: (macLeadingCount > 0 && macLeadingCount === count ? Qt.AlignLeft : Qt.AlignRight)
               | Qt.AlignVCenter
    property int layoutPolicy: DialogCommand.NativeLayout
    buttonLayout: layoutPolicy === DialogCommand.MacLayout ? Basic.DialogButtonBox.MacLayout
                : layoutPolicy === DialogCommand.GnomeLayout ? Basic.DialogButtonBox.GnomeLayout
                                                             : Basic.DialogButtonBox.WinLayout
    background: Rectangle { color: Theme.overlayScrim }
    contentWidth: buttons.implicitWidth
    contentHeight: buttons.implicitHeight
    contentItem: RowLayout {
        id: buttons
        spacing: bar.spacing
        Repeater { model: bar.contentModel }
    }

    // Keep the focused button alive when only its label or enabled state changes.
    onDefinitionsChanged: {
        const sameOrder = definitions.length === formCommands.length && definitions.every((entry, i) =>
            entry.id === formCommands[i].commandId && entry.role === formCommands[i].commandRole)
        if (!sameOrder) {
            while (count > 0)
                removeItem(itemAt(count - 1))
            const items = []
            for (const entry of definitions) {
                const item = command.createObject(bar, { commandId: entry.id, commandRole: entry.role })
                addItem(item)
                items.push(item)
            }
            formCommands = items
        }
        for (let i = 0; i < definitions.length; ++i) {
            const entry = definitions[i]
            const item = formCommands[i]
            item.text = entry.text
            item.enabled = entry.enabled ?? true
            item.accented = entry.accent ?? false
            item.hint = entry.toolTip ?? ""
        }
    }
    function preferredWidth(): real {
        ensurePolished()
        buttons.ensurePolished()
        return leftPadding + naturalContentWidth + rightPadding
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
            DialogFocus.command: commandId
            required property int commandRole
            property string hint
            readonly property int position: ObjectModel.index
            readonly property bool leadingMacRole: commandRole === DialogCommand.ActionRole
            readonly property bool separateDestructive: bar.buttonLayout === Basic.DialogButtonBox.MacLayout
                && commandRole === DialogCommand.DestructiveRole
            readonly property real beforeMargin: separateDestructive && position > 0
                && bar.itemAt(position - 1)?.commandRole !== commandRole ? 28 : 0
            readonly property real afterMargin: separateDestructive && (position + 1 >= bar.count
                || bar.itemAt(position + 1)?.commandRole !== commandRole) ? 28 : 0
            // Qt Quick sorts the roles. Insert the Mac layout's stretch before the trailing group.
            Layout.leftMargin: beforeMargin + (bar.macLeadingCount > 0 && position === bar.macLeadingCount
                ? Math.max(0, bar.availableWidth - bar.naturalContentWidth) : 0)
            Layout.rightMargin: afterMargin
            Basic.DialogButtonBox.buttonRole: {
                switch (commandRole) {
                case DialogCommand.AcceptRole: return Basic.DialogButtonBox.AcceptRole
                case DialogCommand.RejectRole: return Basic.DialogButtonBox.RejectRole
                case DialogCommand.DestructiveRole: return Basic.DialogButtonBox.DestructiveRole
                case DialogCommand.ActionRole: return Basic.DialogButtonBox.ActionRole
                case DialogCommand.YesRole: return Basic.DialogButtonBox.YesRole
                case DialogCommand.NoRole: return Basic.DialogButtonBox.NoRole
                default: return Basic.DialogButtonBox.InvalidRole
                }
            }
            outlined: false
            font: bar.controlFont
            HoverHandler { id: hintPointer; enabled: commandButton.hint.length > 0 }
            Loader {
                active: commandButton.hint.length > 0
                sourceComponent: ScreenToolTip {
                    parent: commandButton
                    text: commandButton.hint
                    pointerPosition: hintPointer.point.position
                    visible: commandButton.enabled && hintPointer.hovered
                }
            }
            onClicked: bar.chosen(commandId)
        }
    }
}
