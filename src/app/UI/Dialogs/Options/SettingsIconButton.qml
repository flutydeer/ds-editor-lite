pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

SettingsButton {
    id: button
    required property string glyph
    required property string label
    flat: true
    width: 28
    height: 28
    Accessible.name: label
    Basic.ToolTip.text: label
    Basic.ToolTip.visible: hovered
    contentItem: Item {
        Image {
            anchors.centerIn: parent
            width: 16
            height: 16
            source: "image://editor-icons/" + button.glyph + "/16/" + button.form.colors[button.enabled ? "control.foreground.default" : "control.foreground.disabled"].toString().slice(1) + "/" + Screen.devicePixelRatio
        }
    }
}
