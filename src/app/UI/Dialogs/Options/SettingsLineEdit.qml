pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui" as Controls

Controls.ThemedTextField {
    id: field
    required property Item form
    colors: form.colors
    originRoot: form
    rootOrigin: form.screenOrigin
    font: form.panel.controlFont

    background: Rectangle {
        radius: 4
        color: field.surface
        border.color: field.colors["control.border.default"]
        Rectangle {
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 6
            height: 1
            color: field.colors[field.editingFocus ? "control.border.focus" : "border.strong"]
        }
    }
}
