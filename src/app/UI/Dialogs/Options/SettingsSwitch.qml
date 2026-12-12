pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Options

Basic.Switch {
    id: button
    DialogFocus.tabStop: true
    required property Item form
    required property var setting
    required property bool saved
    signal changeRequested(bool value)
    objectName: setting.name
    implicitWidth: 40
    implicitHeight: 28
    padding: 0
    hoverEnabled: true
    checked: button.saved
    Accessible.name: setting.label
    Accessible.description: typeof setting.help === "function" ? setting.help() : (setting.help || "")
    onClicked: {
        form.errorText = ""
        changeRequested(checked)
        checked = Qt.binding(() => button.saved)
    }
    onActiveFocusChanged: if (activeFocus) form.revealControl(button)
    indicator: SettingsStroke {
        width: 40; height: 28
        form: button.form
        kind: SettingsControlStroke.Switch
        inactive: button.enabled ? Theme.switchTrackOff : Theme.switchTrackOffDisabled
        active: button.enabled ? Theme.switchTrackOn : Theme.switchTrackOnDisabled
        thumb: button.enabled ? Theme.switchThumbOff : Theme.switchThumbOffDisabled
        thumbOn: button.enabled ? Theme.switchThumbOn : Theme.switchThumbOnDisabled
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
            border.color: Theme.controlBorderFocus
            visible: button.visualFocus
        }
    }
    contentItem: Item {}
    background: Item {}
}
