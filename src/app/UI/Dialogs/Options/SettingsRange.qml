pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Item {
    id: range
    required property Item form
    required property var setting
    readonly property real factor: Math.pow(10, setting.decimals || 0)
    readonly property real saved: Number(form.controller.values[setting.key])
    readonly property real current: slider.pressed ? slider.value : saved
    implicitWidth: (setting.sliderWidth || 256) + spin.implicitWidth + 6
    implicitHeight: 28
    function save(value) {
        form.errorText = ""
        form.controller.commit(setting.key, value)
    }
    Basic.Slider {
        id: slider
        objectName: range.setting.name + "Slider"
        anchors.left: parent.left
        anchors.right: spin.left
        anchors.rightMargin: 6
        height: parent.height
        hoverEnabled: true
        from: range.setting.min
        to: range.setting.max
        stepSize: range.setting.step
        snapMode: Basic.Slider.SnapAlways
        value: range.saved
        Accessible.name: range.setting.label
        onActiveFocusChanged: if (activeFocus) range.form.revealControl(range)
        onMoved: if (!pressed || range.setting.live) range.save(value)
        onPressedChanged: if (!pressed) {
            range.save(value)
            value = Qt.binding(() => range.saved)
        }
        background: Rectangle {
            x: slider.leftPadding
            y: (slider.height - height) / 2
            width: slider.availableWidth
            height: 4
            radius: 2
            color: range.form.colors["control.fill.default"]
            Rectangle {
                width: slider.visualPosition * parent.width
                height: parent.height
                radius: 2
                color: range.form.colors["accent.default"]
            }
        }
        handle: Rectangle {
            x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
            y: (slider.height - height) / 2
            width: 14
            height: width
            radius: width / 2
            color: range.form.colors["accent.default"]
            border.width: slider.visualFocus ? 2 : 0
            border.color: range.form.colors["text.primary"]
        }
    }
    Basic.SpinBox {
        id: spin
        objectName: range.setting.name
        anchors.right: parent.right
        width: implicitWidth
        implicitWidth: range.setting.spinWidth || 76
        implicitHeight: parent.height
        editable: true
        wheelEnabled: false
        from: Math.round(range.setting.min * range.factor)
        to: Math.round(range.setting.max * range.factor)
        stepSize: Math.max(1, Math.round(range.setting.step * range.factor))
        value: Math.round(range.current * range.factor)
        font: range.form.panel.controlFont
        Accessible.name: range.setting.label
        leftPadding: 8
        rightPadding: 20
        topPadding: 0
        bottomPadding: 0
        textFromValue: (value, locale) => Number(value / range.factor).toLocaleString(locale, "f", range.setting.decimals || 0)
        valueFromText: function(text, locale) {
            const value = range.form.controller.evaluateExpression(text)
            return Number.isFinite(value) ? Math.round(value * range.factor) : spin.value
        }
        validator: RegularExpressionValidator { regularExpression: /[^\n]*/ }
        onActiveFocusChanged: if (activeFocus) range.form.revealControl(range)
        onValueModified: {
            range.save(value / range.factor)
            value = Qt.binding(() => Math.round(range.current * range.factor))
        }
        contentItem: TextInput {
            text: spin.displayText
            font: spin.font
            color: range.form.colors["text.primary"]
            verticalAlignment: Text.AlignVCenter
            selectByMouse: true
            renderType: Text.NativeRendering
            validator: spin.validator
            readOnly: !spin.editable
        }
        component StepArrow: Image {
            required property string icon
            x: spin.width - width - 2
            width: 16
            height: spin.height / 2
            source: "image://editor-icons/" + icon + "/16/" + range.form.colors["control.foreground.default"].toString().slice(1) + "/" + Screen.devicePixelRatio + "/svg"
            fillMode: Image.PreserveAspectFit
        }
        up.indicator: StepArrow { y: 0; icon: "chevron_up_16_regular" }
        down.indicator: StepArrow { y: spin.height / 2; icon: "chevron_down_16_regular" }
        background: Controls.ScreenControlShape {
            radius: 4
            fill: range.form.colors["control.fill.default"]
            stroke: range.form.colors[spin.activeFocus ? "control.border.focus" : "control.border.default"]
            originRoot: range.form
            rootOrigin: range.form.screenOrigin
        }
    }
}
