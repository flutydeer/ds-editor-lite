pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui" as Controls

Controls.ThemedTextField {
    required property Item form
    originRoot: form
    rootOrigin: form.screenOrigin
    font: form.panel.controlFont
}
