pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui" as Controls

Controls.ThemedSwitch {
    id: button
    DialogFocus.tabStop: true
    required property Item form
    required property var setting
    required property bool saved
    signal changeRequested(bool value)
    objectName: setting.name
    animationScale: form.panel.animationScale
    checked: button.saved
    Accessible.name: setting.label
    Accessible.description: typeof setting.help === "function" ? setting.help() : (setting.help || "")
    onClicked: {
        form.errorText = ""
        changeRequested(checked)
        checked = Qt.binding(() => button.saved)
    }
    onActiveFocusChanged: if (activeFocus) form.revealControl(button)
}
