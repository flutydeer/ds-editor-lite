pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui" as Controls

Controls.ThemedTextButton {
    id: button
    DialogFocus.tabStop: true
    required property Item form
    minimumLabelWidth: 50
    font: form.panel.controlFont
    onActiveFocusChanged: if (activeFocus) form.revealControl(button)
}
