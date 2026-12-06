pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Basic.TextField {
    id: field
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
    Controls.TextEditContext {
        id: context
        editor: field
        onFocusLost: field.finishEdit()
    }
    Binding on text {
        when: !field.dirty
        value: String(form.settingValues[setting.key] ?? "")
        restoreMode: Binding.RestoreNone
    }
    onTextEdited: dirty = true
    function finishEdit() {
        if (!dirty)
            return
        form.errorText = ""
        form.controller.commit(setting.key, text)
        dirty = false
    }
    onEditingFinished: if (!context.visible) finishEdit()
    onActiveFocusChanged: if (activeFocus) form.revealControl(field)
    background: Rectangle {
        radius: 4
        color: form.colors[field.activeFocus || context.visible ? "surface.input" : "control.fill.default"]
        border.color: form.colors["control.border.default"]
        Rectangle {
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 6
            height: 1
            color: form.colors[field.activeFocus || context.visible ? "control.border.focus" : "border.strong"]
        }
    }
}
