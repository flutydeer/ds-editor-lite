pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Switch {
    id: button
    readonly property bool settingsTabStop: true
    required property Item form
    required property var setting
    objectName: setting.name
    implicitWidth: 40
    implicitHeight: 28
    padding: 0
    hoverEnabled: true
    checked: Boolean(form.settingValues[setting.key])
    Accessible.name: setting.label
    Accessible.description: typeof setting.help === "function" ? setting.help() : (setting.help || "")
    onClicked: {
        form.errorText = ""
        form.controller.commit(setting.key, checked)
        checked = Qt.binding(() => Boolean(form.settingValues[setting.key]))
    }
    onActiveFocusChanged: if (activeFocus) form.revealControl(button)
    indicator: Item {
        width: 40
        height: 28
        Rectangle {
            y: 4
            width: 40
            height: 20
            radius: 10
            color: form.colors[(button.checked ? "switch.trackOn" : "switch.trackOff") + (button.enabled ? "" : ".disabled")]
            border.width: button.visualFocus ? 1 : 0
            border.color: form.colors["accent.default"]
        }
        Rectangle {
            y: Math.floor((parent.height - height) / 2)
            x: 10 + 20 * button.visualPosition - width / 2
            width: button.hovered ? 12 : 10
            height: width
            radius: width / 2
            color: form.colors[(button.checked ? "switch.thumbOn" : "switch.thumbOff") + (button.enabled ? "" : ".disabled")]
        }
    }
    contentItem: Item {}
    background: Item {}
}
