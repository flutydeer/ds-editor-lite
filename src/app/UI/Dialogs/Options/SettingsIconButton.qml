pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui" as Controls

SettingsButton {
    id: button
    required property string glyph
    required property string label
    flat: true
    width: 28
    height: 28
    Accessible.name: label
    Controls.HoverToolTip {
        colors: button.form.colors
        text: button.label
        pressed: button.down
    }
    contentItem: Item {
        Image {
            anchors.centerIn: parent
            width: 16
            height: 16
            source: "image://editor-icons/" + button.glyph + "/16/" + button.form.colors[button.enabled ? "control.foreground.default" : "control.foreground.disabled"].toString().slice(1) + "/" + Screen.devicePixelRatio
        }
    }
}
