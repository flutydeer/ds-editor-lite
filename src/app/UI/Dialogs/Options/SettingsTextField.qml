pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TextField {
    id: editor
    readonly property bool settingsTabStop: true
    required property Item form
    required property var setting
    objectName: setting.name
    implicitWidth: setting.width || 80
    implicitHeight: 28
    leftPadding: 11
    rightPadding: 9
    topPadding: 0
    bottomPadding: 0
    selectByMouse: true
    renderType: Text.NativeRendering
    selectionColor: form.colors["selection.textFill"]
    selectedTextColor: form.colors["selection.text"]
    font: form.panel.controlFont
    color: form.colors["control.foreground.default"]
    Accessible.name: setting.label
    Accessible.description: setting.help || ""
    property bool dirty: false
    Binding on text {
        when: !editor.dirty
        value: String(form.settingValues[setting.key] ?? "")
        restoreMode: Binding.RestoreNone
    }
    onTextEdited: dirty = true
    onEditingFinished: {
        if (!dirty)
            return
        form.errorText = ""
        form.controller.commit(setting.key, text)
        dirty = false
    }
    onActiveFocusChanged: if (activeFocus) form.revealControl(editor)
    background: Rectangle {
        radius: 4
        color: form.colors[editor.activeFocus ? "surface.input" : "control.fill.default"]
        border.color: form.colors["control.border.default"]
        Rectangle {
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 6
            height: 1
            color: form.colors[editor.activeFocus ? "control.border.focus" : "border.strong"]
        }
    }
}
