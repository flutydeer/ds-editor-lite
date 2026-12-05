pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

ColumnLayout {
    id: form
    required property var controller
    required property font controlFont
    required property var divisions
    required property int rowSpacing
    required property int columnSpacing
    property point rootOrigin
    readonly property var colors: controller.dialogColors
    spacing: rowSpacing
    RowLayout {
        Layout.fillWidth: true
        spacing: form.columnSpacing
        ScreenLabel {
            id: gridLabel
            text: qsTranslate("QuantizeDialog", "Grid:")
            font: form.controlFont
            color: form.colors["control.foreground.default"]
            backgroundColor: form.colors["surface.window"]
            originRoot: form
            rootOrigin: form.rootOrigin
        }
        ThemedChoice {
            objectName: "quantizeGrid"
            Layout.fillWidth: true
            colors: form.colors
            underlyingColor: form.colors["surface.window"]
            originRoot: form
            rootOrigin: form.rootOrigin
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
        colors: form.colors
        originRoot: form
        rootOrigin: form.rootOrigin
        checked: form.controller.quantizeStart
        onToggled: form.controller.quantizeStart = checked
    }
    DialogCheckBox {
        objectName: "quantizeLength"
        text: qsTranslate("QuantizeDialog", "Quantize length")
        font: form.controlFont
        colors: form.colors
        originRoot: form
        rootOrigin: form.rootOrigin
        checked: form.controller.quantizeLength
        onToggled: form.controller.quantizeLength = checked
    }
}
