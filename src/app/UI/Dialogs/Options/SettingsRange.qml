pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Options
import "qrc:/ui" as Controls

Item {
    id: range
    required property Item form
    required property var setting
    property real spinEndMargin: 0
    readonly property real factor: Math.pow(10, setting.decimals || 0)
    readonly property real saved: Number(form.settingValues[setting.key])
    readonly property real current: slider.pointerDown ? slider.displayValue : saved
    readonly property bool logarithmic: !!setting.decibels
    function sliderPosition(value) { return logarithmic ? form.controller.decibelsToSlider(value) : value }
    function sliderReading(value) { return logarithmic ? form.controller.sliderToDecibels(value) : value }
    function formatNumber(value, locale) {
        const number = Number(value).toLocaleString(locale, "f", setting.decimals || 0)
        return locale.groupSeparator ? number.split(locale.groupSeparator).join("") : number
    }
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
        background: SettingsStroke {
            x: 0; y: 0
            width: slider.width; height: slider.height
            form: range.form
            kind: SettingsControlStroke.Slider
            inactive: slider.trackInactiveColor
            active: form.colors["slider.track.active"]
            thumb: form.colors["slider.thumb.fill"]
            border: form.colors[slider.visualFocus ? "control.border.focus" : "slider.thumb.border"]
            position: slider.visualPosition
            startPosition: (range.sliderPosition(range.setting.activeStart ?? 0) - slider.from) / (slider.to - slider.from)
            thumbScale: (slider.pointerDown ? 114 : slider.hovered ? 77 : 102) / 255
            Behavior on thumbScale {
                enabled: range.form.panel.animationScale > 0
                NumberAnimation { duration: Math.round(150 * range.form.panel.animationScale); easing.type: Easing.OutCubic }
            }
        }
        handle: Item { width: 16; height: 16 }
    }
    Basic.SpinBox {
        id: spin
        readonly property bool settingsTabStop: true
        objectName: range.setting.name
        readonly property real numericValue: value / range.factor
        readonly property bool editingFocus: activeFocus || editContext.visible
        anchors.right: parent.right
        anchors.rightMargin: range.spinEndMargin
        width: implicitWidth
        implicitWidth: range.setting.spinWidth || Math.ceil(96 + Math.max(
            spinMetrics.advanceWidth(range.formatNumber(range.setting.min, locale)),
            spinMetrics.advanceWidth(range.formatNumber(range.setting.max, locale)),
            spinMetrics.advanceWidth(range.setting.special || "")))
        implicitHeight: 28
        editable: true
        wheelEnabled: false
        hoverEnabled: true
        from: Math.round(range.setting.min * range.factor)
        to: Math.round(range.setting.max * range.factor)
        stepSize: Math.max(1, Math.round(range.setting.step * range.factor))
        value: Math.round(range.current * range.factor)
        font: range.form.panel.controlFont
        Accessible.name: range.setting.label
        leftPadding: range.setting.spinWidth ? 8 : 10
        rightPadding: 52
        topPadding: 0
        bottomPadding: 0
        textFromValue: (value, locale) => range.setting.special && value === from
                                         ? range.setting.special
                                         : range.formatNumber(value / range.factor, locale)
        function parseValue(text) {
            const value = range.form.controller.evaluateExpression(text)
            return Number.isFinite(value) ? Math.round(value * range.factor) : spin.value
        }
        // SpinBox attempts to commit when its focus scope passes focus to the menu.
        valueFromText: (text, locale) => editContext.ownsFocus() ? value : parseValue(text)
        validator: RegularExpressionValidator { regularExpression: /[^\n]*/ }
        onActiveFocusChanged: if (activeFocus) range.form.revealControl(range)
        function saveValue() {
            if (value !== Math.round(range.current * range.factor))
                range.save(value / range.factor)
            value = Qt.binding(() => Math.round(range.current * range.factor))
        }
        onValueModified: saveValue()
        function finishEdit(steps) {
            value = parseValue(number.text) + steps * stepSize
            saveValue()
            number.text = Qt.binding(() => spin.displayText)
        }
        Controls.TextEditContext {
            id: editContext
            editor: number
            hitArea: spin
            step: steps => spin.finishEdit(steps)
            onFocusLost: spin.finishEdit(0)
        }
        contentItem: TextInput {
            id: number
            objectName: spin.objectName + "Edit"
            text: spin.displayText
            font: spin.font
            color: range.form.colors["text.primary"]
            selectionColor: range.form.colors["selection.textFill"]
            selectedTextColor: range.form.colors["selection.text"]
            verticalAlignment: Text.AlignVCenter
            selectByMouse: true
            renderType: Text.NativeRendering
            validator: spin.validator
            readOnly: !spin.editable
        }
        FontMetrics { id: spinMetrics; font: spin.font }
        component StepArrow: Item {
            required property string icon
            required property bool increase
            readonly property var step: increase ? spin.up : spin.down
            width: 24
            height: 24
            x: spin.width - width - (increase ? 28 : 4)
            y: Math.floor((spin.height - height) / 2)
            Rectangle {
                anchors.fill: parent
                radius: 4
                color: parent.step.pressed ? range.form.colors["control.fill.pressed"]
                       : parent.step.hovered ? range.form.colors["control.fill.hover"] : "transparent"
            }
            Image {
                anchors.centerIn: parent
                width: 16
                height: 16
                source: "image://editor-icons/" + parent.icon + "/16/"
                        + range.form.colors[spin.enabled ? "control.foreground.default" : "control.foreground.disabled"].toString().slice(1)
                        + "/" + Screen.devicePixelRatio + "/svg"
            }
        }
        up.indicator: StepArrow { increase: true; icon: "chevron_up_16_regular" }
        down.indicator: StepArrow { increase: false; icon: "chevron_down_16_regular" }
        background: Controls.ScreenControlShape {
            radius: 4
            fill: range.form.colors[spin.editingFocus ? "surface.input" : "control.fill.default"]
            stroke: range.form.colors["control.border.default"]
            originRoot: range.form
            rootOrigin: range.form.screenOrigin
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 6
                height: 1
                color: range.form.colors[spin.editingFocus ? "control.border.focus" : "border.strong"]
            }
        }
    }
}
