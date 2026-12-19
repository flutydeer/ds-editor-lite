pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

SettingsLineEdit {
    id: field
    DialogFocus.tabStop: true
    required property var setting
    objectName: setting.name
    implicitWidth: setting.width || 80
    Accessible.name: setting.label
    Accessible.description: setting.help || ""
    property bool dirty: false
    Connections {
        target: field.editContext
        function onFocusLost() { field.finishEdit() }
    }
    Binding on text {
        when: !field.dirty
        value: String(form.settingValues.get(setting.key) ?? "")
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
    onEditingFinished: if (!editContext.ownsFocus()) finishEdit()
    onActiveFocusChanged: if (activeFocus) form.revealControl(field)
}
