pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Item {
    id: range
    required property Item form
    required property var setting
    property real spinEndMargin: 0
    readonly property real factor: Math.pow(10, setting.decimals || 0)
    readonly property real saved: Number(form.settingValues.get(setting.key))
    readonly property real current: slider.pointerDown ? slider.displayValue : saved
    readonly property bool logarithmic: !!setting.decibels
    function sliderPosition(value) { return logarithmic ? form.controller.decibelsToSlider(value) : value }
    function sliderReading(value) { return logarithmic ? form.controller.sliderToDecibels(value) : value }
    function formatNumber(value, locale) {
        const number = Number(value).toLocaleString(locale, "f", setting.decimals || 0)
        return locale.groupSeparator ? number.split(locale.groupSeparator).join("") : number
    }
    implicitWidth: (setting.spinOnly ? 0 : slider.implicitWidth + 6) + spin.implicitWidth
    implicitHeight: setting.stacked ? 52 : 28
    function save(value) {
        form.errorText = ""
        form.controller.commit(setting.key, value)
    }
    Basic.Slider {
        id: slider
        DialogFocus.tabStop: true
        objectName: range.setting.name + "Slider"
        anchors.left: parent.left
        anchors.right: range.setting.stacked ? parent.right : spin.left
        anchors.rightMargin: range.setting.stacked ? 0 : 6
        y: range.setting.stacked ? 32 : (parent.height - height) / 2
        implicitWidth: range.setting.sliderWidth || 256
        height: 20
        visible: !range.setting.spinOnly
        hoverEnabled: true
        property bool pointerDown: false
        property real previewPosition: 0
        function setFromPointer(x) {
            const pos = Math.max(0, Math.min(1, (x - leftPadding) / availableWidth))
            const raw = from + pos * (to - from)
            previewPosition = stepSize > 0 ? from + Math.round((raw - from) / stepSize) * stepSize : raw
            if (range.setting.live)
                range.form.controller.preview(range.setting.key, displayValue)
        }
        leftPadding: height / 2
        rightPadding: height / 2
        readonly property real displayValue: range.sliderReading(value)
        readonly property color trackInactiveColor: Theme.sliderTrackInactive
        from: range.sliderPosition(range.setting.min)
        to: range.sliderPosition(range.setting.max)
        stepSize: range.logarithmic ? 0 : range.setting.step
        snapMode: Basic.Slider.SnapAlways
        SettingsBinding on value {
            id: sliderValue
            value: slider.pointerDown ? slider.previewPosition : range.sliderPosition(range.saved)
            onRequested: proposed => range.save(range.sliderReading(Math.max(slider.from, Math.min(slider.to, proposed))))
        }
        Accessible.name: range.setting.label
        onActiveFocusChanged: if (activeFocus) range.form.revealControl(range)
        onMoved: sliderValue.submit(value)
        Keys.onPressed: function(event) {
            switch (event.key) {
            case Qt.Key_Home: sliderValue.submit(from); break
            case Qt.Key_End: sliderValue.submit(to); break
            case Qt.Key_PageUp: sliderValue.submit(value + 10); break
            case Qt.Key_PageDown: sliderValue.submit(value - 10); break
            case Qt.Key_Return:
            case Qt.Key_Space: sliderValue.submit(range.sliderPosition(range.setting.defaultValue || 0)); break
            default: return
            }
            event.accepted = true
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            property real startX: 0
            onPressed: function(mouse) {
                slider.forceActiveFocus(Qt.MouseFocusReason)
                startX = mouse.x
                slider.previewPosition = slider.value
                slider.pointerDown = true
                const thumb = slider.leftPadding + slider.visualPosition * slider.availableWidth
                if (Math.abs(mouse.x - thumb) > slider.height / 2)
                    slider.setFromPointer(mouse.x)
            }
            onPositionChanged: mouse => { if (pressed && mouse.x !== startX) slider.setFromPointer(mouse.x) }
            onReleased: {
                if (!slider.pointerDown) return
                const position = slider.value
                slider.pointerDown = false
                sliderValue.submit(position)
            }
            onCanceled: {
                slider.pointerDown = false
                if (range.setting.live) range.form.controller.preview(range.setting.key, range.saved)
            }
            onDoubleClicked: function(mouse) {
                const thumb = slider.leftPadding + slider.visualPosition * slider.availableWidth
                if (Math.abs(mouse.x - thumb) <= slider.height / 2) {
                    slider.pointerDown = false
                    sliderValue.submit(range.sliderPosition(range.setting.defaultValue || 0))
                }
            }
        }
        background: Shape {
            id: track
            readonly property real start: (range.sliderPosition(range.setting.activeStart ?? 0) - slider.from)
                                          / (slider.to - slider.from)
            readonly property real thumbX: slider.leftPadding + Math.trunc(slider.visualPosition * slider.availableWidth)
            preferredRendererType: Shape.CurveRenderer
            component Rail: ShapePath {
                strokeWidth: Math.floor(slider.height / 3)
                capStyle: ShapePath.RoundCap
                startY: slider.height / 2
            }
            Rail {
                strokeColor: slider.trackInactiveColor
                startX: slider.leftPadding
                PathLine { x: slider.width - slider.rightPadding - 1; y: slider.height / 2 }
            }
            Rail {
                strokeColor: Theme.sliderTrackActive
                startX: slider.leftPadding + Math.trunc(track.start * slider.availableWidth)
                PathLine { x: track.thumbX; y: slider.height / 2 }
            }
        }
        handle: Shape {
            id: thumb
            preferredRendererType: Shape.CurveRenderer
            // A thinner ring exposes more of the fill on hover, keeping the centre fixed.
            property real ringWidth: slider.height / 2 * (slider.pointerDown ? 0.45 : slider.hovered ? 0.3 : 0.4)
            x: track.thumbX - width / 2
            y: (slider.height - height) / 2
            width: slider.height
            height: width
            ShapePath {
                strokeWidth: thumb.ringWidth
                strokeColor: slider.visualFocus ? Theme.controlBorderFocus : Theme.sliderThumbBorder
                fillColor: Theme.sliderThumbFill
                PathAngleArc {
                    centerX: thumb.width / 2
                    centerY: thumb.height / 2
                    radiusX: centerX - thumb.ringWidth
                    radiusY: radiusX
                    sweepAngle: 360
                }
            }
            Behavior on ringWidth {
                enabled: range.form.panel.animationScale > 0
                NumberAnimation { duration: Math.round(150 * range.form.panel.animationScale); easing.type: Easing.OutCubic }
            }
        }
    }
    Basic.SpinBox {
        id: spin
        DialogFocus.tabStop: true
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
        implicitHeight: UiMetrics.controlHeight
        editable: true
        wheelEnabled: false
        hoverEnabled: true
        from: Math.round(range.setting.min * range.factor)
        to: Math.round(range.setting.max * range.factor)
        stepSize: Math.max(1, Math.round(range.setting.step * range.factor))
        SettingsBinding on value {
            id: spinValue
            value: Math.round(range.current * range.factor)
            onRequested: proposed => {
                const bounded = Math.max(spin.from, Math.min(spin.to, proposed))
                if (bounded !== spinValue.value)
                    range.save(bounded / range.factor)
            }
        }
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
        onValueModified: spinValue.submit(value)
        function finishEdit(steps) {
            spinValue.submit(parseValue(number.text) + steps * stepSize)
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
            Binding on text {
                value: spin.displayText
                when: !spinValue.submitting
                restoreMode: Binding.RestoreNone
            }
            font: spin.font
            color: Theme.textPrimary
            selectionColor: Theme.selectionTextFill
            selectedTextColor: Theme.selectionText
            verticalAlignment: Text.AlignVCenter
            selectByMouse: true
            validator: spin.validator
            readOnly: !spin.editable
        }
        FontMetrics { id: spinMetrics; font: spin.font }
        component StepArrow: Item {
            required property string icon
            required property bool increase
            readonly property var step: increase ? spin.up : spin.down
            width: UiMetrics.compactHeight
            height: UiMetrics.compactHeight
            x: spin.width - width - (increase ? 28 : 4)
            y: Math.floor((spin.height - height) / 2)
            Rectangle {
                anchors.fill: parent
                radius: UiMetrics.fieldRadius
                color: parent.step.pressed ? Theme.controlFillPressed
                       : parent.step.hovered ? Theme.controlFillHover : "transparent"
            }
            Controls.EditorIcon {
                anchors.centerIn: parent
                glyph: parent.icon
                tint: spin.enabled ? Theme.controlForegroundDefault : Theme.controlForegroundDisabled
            }
        }
        up.indicator: StepArrow { increase: true; icon: "chevron_up_16_regular" }
        down.indicator: StepArrow { increase: false; icon: "chevron_down_16_regular" }
        background: Controls.FieldBackground {
            radius: UiMetrics.fieldRadius
            fill: spin.editingFocus ? Theme.surfaceInput : Theme.controlFillDefault
            editing: spin.editingFocus
        }
    }
}
