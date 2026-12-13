pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Switch {
    id: button
    required property Item form
    required property real animationScale
    implicitWidth: 40
    implicitHeight: 28
    padding: 0
    hoverEnabled: true
    indicator: FormStroke {
        width: button.implicitWidth
        height: button.implicitHeight
        form: button.form
        kind: FormStrokeRaster.Switch
        inactive: button.enabled ? Theme.switchTrackOff : Theme.switchTrackOffDisabled
        active: button.enabled ? Theme.switchTrackOn : Theme.switchTrackOnDisabled
        thumb: button.enabled ? Theme.switchThumbOff : Theme.switchThumbOffDisabled
        thumbOn: button.enabled ? Theme.switchThumbOn : Theme.switchThumbOnDisabled
        position: button.visualPosition
        thumbScale: button.pressed ? 0.85 : button.hovered && button.enabled ? 1.25 : 1
        Behavior on position {
            enabled: button.animationScale > 0
            NumberAnimation { duration: Math.round(400 * button.animationScale); easing.type: Easing.OutBack }
        }
        Behavior on thumbScale {
            enabled: button.animationScale > 0
            NumberAnimation { duration: Math.round(200 * button.animationScale); easing.type: Easing.OutCubic }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: 2
            color: "transparent"; border.width: 1; radius: 6
            border.color: Theme.controlBorderFocus
            visible: button.visualFocus
        }
    }
    contentItem: null
    background: null
}
