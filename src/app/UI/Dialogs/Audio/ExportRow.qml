pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options
import ".."
import "../options"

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
    readonly property real line: divider ? 8 : 0
    readonly property real contentHeight: Math.max(control.implicitHeight,
                                                    title.implicitHeight + (help.visible ? 2 + help.implicitHeight : 0))
    width: parent.width
    implicitWidth: title.implicitWidth + gap + control.implicitWidth + 6
    implicitHeight: line + 6 + contentHeight
    SettingsStroke {
        width: parent.width
        height: 8
        form: row.form
        kind: SettingsControlStroke.Divider
        inactive: row.form.colors["border.subtle"]
        visible: row.divider
    }
    ScreenLabel {
        id: title
        x: 0
        y: row.line + 3
        width: help.visible ? slot.x - row.gap - 6 : Math.max(0, slot.x - 6)
        height: help.visible ? implicitHeight : row.contentHeight
        text: row.label
        mnemonicFlags: platformMnemonicFlags
        elide: Qt.ElideNone
        font: row.form.labelFont(13)
        color: row.form.colors["text.primary"]
        backgroundColor: row.form.colors["surface.panel"]
        originRoot: row.form
        rootOrigin: row.form.rootOrigin
    }
    ScreenLabel {
        id: help
        x: 0
        y: title.y + title.height + 2
        width: Math.max(0, slot.x - row.gap - 6)
        height: implicitHeight
        visible: row.description.length > 0
        text: row.description
        font: row.form.labelFont(12)
        color: row.form.colors["text.secondary"]
        backgroundColor: row.form.colors["surface.panel"]
        originRoot: row.form
        rootOrigin: row.form.rootOrigin
        wrap: true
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
