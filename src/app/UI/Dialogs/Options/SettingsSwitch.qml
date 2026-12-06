pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Options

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
    indicator: SettingsStroke {
        width: 40; height: 28
        form: button.form
        kind: SettingsControlStroke.Switch
        property string stateSuffix: button.enabled ? "" : ".disabled"
        inactive: form.colors["switch.trackOff" + stateSuffix]
        active: form.colors["switch.trackOn" + stateSuffix]
        thumb: form.colors["switch.thumbOff" + stateSuffix]
        thumbOn: form.colors["switch.thumbOn" + stateSuffix]
        position: button.visualPosition
        thumbScale: button.pressed ? 0.85 : button.hovered && button.enabled ? 1.25 : 1
        Behavior on position {
            enabled: button.form.panel.animationScale > 0
            NumberAnimation { duration: Math.round(400 * button.form.panel.animationScale); easing.type: Easing.OutBack }
        }
        Behavior on thumbScale {
            enabled: button.form.panel.animationScale > 0
            NumberAnimation { duration: Math.round(200 * button.form.panel.animationScale); easing.type: Easing.OutCubic }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: 2
            color: "transparent"; border.width: 1; radius: 6
            border.color: button.form.colors["control.border.focus"]
            visible: button.visualFocus
        }
    }
    contentItem: Item {}
    background: Item {}
}
