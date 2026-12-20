pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import ".."

Item {
    id: row
    required property Item form
    required property string label
    required property Item control
    property Item mnemonicTarget: control
    signal mnemonicActivated()
    property string description
    property bool divider: true
    property bool expand: false
    property int gap: 40
    readonly property real line: divider ? separator.height : 0
    readonly property real contentHeight: Math.max(control.implicitHeight,
                                                    title.implicitHeight + (help.visible ? 2 + help.implicitHeight : 0))
    width: parent.width
    implicitWidth: title.implicitWidth + gap + control.implicitWidth + 6
    implicitHeight: line + 6 + contentHeight
    FormDivider {
        id: separator
        visible: row.divider
    }
    MnemonicLabel {
        id: title
        x: 0
        y: row.line + 3
        width: help.visible ? slot.x - row.gap - 6 : Math.max(0, slot.x - 6)
        height: help.visible ? implicitHeight : row.contentHeight
        sourceText: row.label
        elide: Qt.ElideNone
        font: row.form.labelFont(UiMetrics.labelPixels)
        color: Theme.textPrimary
    }
    ThemedLabel {
        id: help
        x: 0
        y: title.y + title.height + 2
        width: Math.max(0, slot.x - row.gap - 6)
        height: implicitHeight
        visible: row.description.length > 0
        text: row.description
        font: row.form.labelFont(UiMetrics.captionPixels)
        color: Theme.textSecondary
        wrapMode: Text.WordWrap
    }
    Item {
        id: slot
        anchors.right: parent.right
        y: row.line + 3 + Math.floor((row.contentHeight - height) / 2)
        width: row.expand ? Math.max(0, parent.width - title.implicitWidth - row.gap - 6)
                          : Math.min(parent.width, row.control.implicitWidth)
        height: row.control.implicitHeight
    }
    Shortcut {
        sequence: row.form.editor.mnemonic(row.label)
        enabled: row.visible && row.mnemonicTarget.visible && row.mnemonicTarget.enabled
        onActivated: {
            row.mnemonicTarget.forceActiveFocus(Qt.ShortcutFocusReason)
            row.mnemonicActivated()
        }
        onActivatedAmbiguously: row.mnemonicTarget.forceActiveFocus(Qt.ShortcutFocusReason)
    }
    Component.onCompleted: {
        control.parent = slot
        control.anchors.fill = slot
    }
}
