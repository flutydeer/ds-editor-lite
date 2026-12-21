pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import DsEditor.Controls
import DsEditor.Theme

ColumnLayout {
    id: form
    objectName: "clipPropertiesForm"
    required property var dialog
    readonly property font controlFont: ControlStyle.controlFont
    implicitWidth: 320
    spacing: UiMetrics.controlSpacing

    RowLayout {
        Layout.fillWidth: true
        spacing: UiMetrics.controlSpacing
        ThemedLabel {
            id: gainLabel
            objectName: "clipGainLabel"
            text: qsTranslate("ClipPropertiesDialog", "Gain (dB)")
            font: form.controlFont
            color: Theme.controlForegroundDefault
        }
        ExpressionField {
            id: gainField
            objectName: "clipGainField"
            Layout.fillWidth: true
            Layout.preferredWidth: 152
            Layout.minimumWidth: 96
            font: form.controlFont
            formattedValue: form.dialog.gainText
            commitValue: text => form.dialog.setGainFromText(text)
            retainInvalidText: true
            onStepped: steps => form.dialog.stepGain(steps)
            onConfirmed: form.dialog.accept()
            Accessible.name: gainLabel.text
            Component.onCompleted: forceActiveFocus()
        }
        ThemedTextButton {
            id: resetGain
            objectName: "btnResetClipGain"
            text: qsTranslate("ClipPropertiesDialog", "Reset")
            font: form.controlFont
            Accessible.name: qsTranslate("ClipPropertiesDialog", "Reset gain to 0 dB")
            onClicked: {
                gainField.discard()
                form.dialog.resetGain()
            }
        }
    }
    DialogCheckBox {
        objectName: "clipMuteCheckBox"
        text: qsTranslate("ClipPropertiesDialog", "Mute")
        font: form.controlFont
        checked: form.dialog.muted
        onToggled: form.dialog.muted = checked
    }
}
