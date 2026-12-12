pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import "qrc:/ui" as Controls

Controls.ThemedTextField {
    id: field
    required property Item form
    originRoot: form
    rootOrigin: form.screenOrigin
    font: form.panel.controlFont

    background: Rectangle {
        radius: 4
        color: field.surface
        border.color: Theme.controlBorderDefault
        Rectangle {
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 6
            height: 1
            color: field.editingFocus ? Theme.controlBorderFocus : Theme.borderStrong
        }
    }
}
