pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

ColumnLayout {
    id: form
    required property var controller
    readonly property font controlFont: ControlStyle.controlFont
    required property var divisions
    required property int rowSpacing
    required property int columnSpacing
    spacing: rowSpacing
    RowLayout {
        Layout.fillWidth: true
        spacing: form.columnSpacing
        ThemedLabel {
            id: gridLabel
            text: qsTranslate("QuantizeDialog", "Grid:")
            font: form.controlFont
            color: Theme.controlForegroundDefault
        }
        ThemedChoice {
            objectName: "quantizeGrid"
            Layout.fillWidth: true
            font: form.controlFont
            model: form.divisions
            currentIndex: form.controller.gridIndex
            onActivated: index => form.controller.gridIndex = index
            wheelEnabled: true
            maximumPopupHeight: 360
            popupType: Basic.Popup.Window
            Accessible.name: gridLabel.text
        }
    }
    DialogCheckBox {
        objectName: "quantizeStart"
        text: qsTranslate("QuantizeDialog", "Quantize start position")
        font: form.controlFont
        checked: form.controller.quantizeStart
        onToggled: form.controller.quantizeStart = checked
    }
    DialogCheckBox {
        objectName: "quantizeLength"
        text: qsTranslate("QuantizeDialog", "Quantize length")
        font: form.controlFont
        checked: form.controller.quantizeLength
        onToggled: form.controller.quantizeLength = checked
    }
}
