pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Item {
    id: range
    required property Item form
    required property var setting
    readonly property real factor: Math.pow(10, setting.decimals || 0)
    readonly property real saved: Number(form.settingValues[setting.key])
    readonly property real current: slider.pointerDown ? slider.displayValue : saved
    readonly property bool logarithmic: !!setting.decibels
    function sliderPosition(value) { return logarithmic ? form.controller.decibelsToSlider(value) : value }
    function sliderReading(value) { return logarithmic ? form.controller.sliderToDecibels(value) : value }
    implicitWidth: (setting.spinOnly ? 0 : (setting.sliderWidth || 256) + 6) + spin.implicitWidth
    implicitHeight: setting.stacked ? 52 : 28
    function save(value) {
        form.errorText = ""
        form.controller.commit(setting.key, value)
    }
    Basic.Slider {
        id: slider
        readonly property bool settingsTabStop: true
        objectName: range.setting.name + "Slider"
        anchors.left: parent.left
        anchors.right: range.setting.stacked ? parent.right : spin.left
        anchors.rightMargin: range.setting.stacked ? 0 : 6
        y: range.setting.stacked ? 32 : (parent.height - height) / 2
        height: 20
        visible: !range.setting.spinOnly
        hoverEnabled: true
        property bool pointerDown: false
        function setFromPointer(x) {
            const pos = Math.max(0, Math.min(1, (x - leftPadding) / availableWidth))
            const raw = from + pos * (to - from)
            value = stepSize > 0 ? from + Math.round((raw - from) / stepSize) * stepSize : raw
            if (range.setting.live)
                range.form.controller.preview(range.setting.key, displayValue)
        }
        leftPadding: height / 2
        rightPadding: height / 2
        readonly property real displayValue: range.sliderReading(value)
        readonly property color trackInactiveColor: range.form.colors["slider.track.inactive"]
        from: range.sliderPosition(range.setting.min)
        to: range.sliderPosition(range.setting.max)
        stepSize: range.logarithmic ? 0 : range.setting.step
        snapMode: Basic.Slider.SnapAlways
        value: range.sliderPosition(range.saved)
        Accessible.name: range.setting.label
        onActiveFocusChanged: if (activeFocus) range.form.revealControl(range)
        function applyPosition() {
            range.save(displayValue)
            value = Qt.binding(() => range.sliderPosition(range.saved))
        }
        onMoved: applyPosition()
        Keys.onPressed: function(event) {
            switch (event.key) {
            case Qt.Key_Home: value = from; break
            case Qt.Key_End: value = to; break
            case Qt.Key_PageUp: value = Math.min(to, value + 10); break
            case Qt.Key_PageDown: value = Math.max(from, value - 10); break
            case Qt.Key_Return:
            case Qt.Key_Space: value = range.sliderPosition(range.setting.defaultValue || 0); break
            default: return
            }
            applyPosition()
            event.accepted = true
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            property real startX: 0
            onPressed: function(mouse) {
                slider.forceActiveFocus(Qt.MouseFocusReason)
                startX = mouse.x
                slider.pointerDown = true
                const thumb = slider.leftPadding + slider.visualPosition * slider.availableWidth
                if (Math.abs(mouse.x - thumb) > slider.height / 2)
                    slider.setFromPointer(mouse.x)
            }
            onPositionChanged: mouse => { if (pressed && mouse.x !== startX) slider.setFromPointer(mouse.x) }
            onReleased: {
                slider.pointerDown = false
                slider.applyPosition()
            }
            onCanceled: {
                slider.pointerDown = false
                if (range.setting.live) range.form.controller.preview(range.setting.key, range.saved)
                slider.value = Qt.binding(() => range.sliderPosition(range.saved))
            }
            onDoubleClicked: function(mouse) {
                const thumb = slider.leftPadding + slider.visualPosition * slider.availableWidth
                if (Math.abs(mouse.x - thumb) <= slider.height / 2) {
                    slider.value = range.sliderPosition(range.setting.defaultValue || 0)
                    slider.applyPosition()
                }
            }
        }
        background: Rectangle {
            x: slider.leftPadding
            y: (slider.height - height) / 2
            width: slider.availableWidth
            height: Math.floor(slider.height / 3)
            radius: height / 2
            color: slider.trackInactiveColor
            Rectangle {
                readonly property real start: (range.sliderPosition(range.setting.activeStart ?? 0) - slider.from) / (slider.to - slider.from)
                x: Math.min(slider.visualPosition, start) * parent.width
                width: Math.abs(slider.visualPosition - start) * parent.width
                height: parent.height
                radius: height / 2
                color: range.form.colors["slider.track.active"]
            }
        }
        handle: Rectangle {
            x: slider.leftPadding + slider.visualPosition * slider.availableWidth - width / 2
            y: (slider.height - height) / 2
            width: 16
            height: width
            radius: width / 2
            color: range.form.colors["slider.thumb.fill"]
            border.width: slider.pressed ? 4 : slider.hovered ? 3 : 4
            border.color: range.form.colors[slider.visualFocus ? "control.border.focus" : "slider.thumb.border"]
        }
    }
    Basic.SpinBox {
        id: spin
        readonly property bool settingsTabStop: true
        objectName: range.setting.name
        readonly property real numericValue: value / range.factor
        anchors.right: parent.right
        anchors.rightMargin: range.setting.stacked ? 18 : 0
        width: implicitWidth
        implicitWidth: range.setting.spinWidth || 76
        implicitHeight: 28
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
        textFromValue: (value, locale) => range.setting.special && value === from ? range.setting.special : Number(value / range.factor).toLocaleString(locale, "f", range.setting.decimals || 0)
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
            objectName: spin.objectName + "Edit"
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
