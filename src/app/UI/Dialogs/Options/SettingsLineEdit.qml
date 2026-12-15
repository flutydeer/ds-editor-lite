pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui" as Controls

Controls.ThemedTextField {
    required property Item form
    font: form.panel.controlFont
}
