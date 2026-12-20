pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Item {
    id: form
    required property QtObject editor
    required property bool popup
    readonly property int margin: popup ? (frame.nativeFrame ? 12 : 13) : 0
    readonly property int editorHeight: editor.isTempo ? 82 : 64
    readonly property int fieldSpacing: 6
    readonly property real meterSeparatorWidth: slash.implicitWidth + 2 * fieldSpacing
    readonly property real denominatorWidth: Math.max(denominator.implicitWidth,
        denominator.contentItem.implicitWidth + denominator.leftPadding + denominator.rightPadding + 1)
    readonly property real minimumBodyWidth: editor.isTempo
        ? Math.max(popup ? 160 - 2 * margin : 136, number.implicitWidth, tap.implicitWidth)
        : Math.max(presetWidth, 2 * Math.max(number.implicitWidth, denominatorWidth) + meterSeparatorWidth)
    readonly property real presetWidth: Math.ceil(preset0.implicitWidth + preset1.implicitWidth + preset2.implicitWidth + preset3.implicitWidth + 18)
    implicitWidth: Math.max(minimumBodyWidth, popup ? heading.implicitWidth : 0) + 2 * margin
    implicitHeight: editorHeight + 2 * margin + (popup ? heading.implicitHeight + 8 : 0)
    width: implicitWidth; height: implicitHeight
    property QtObject transport
    property QtObject dialog
    Connections {
        target: form.transport ?? null
        function onEscapePressed() {
            if (number.dismissMenu()) return
            if (denominator.popup.visible) {
                denominator.popup.close()
                return
            }
            number.discard()
            form.transport.cancelEditing()
        }
    }
    Connections {
        target: form.dialog ?? null
        function onSubmitRequested() {
            if (number.finish()) form.dialog.confirmInput()
        }
    }

    PopupSurface {
        id: frame
        anchors.fill: parent
        visible: form.popup
    }
    ThemedLabel {
        id: heading
        x: form.margin; y: form.margin
        width: form.width - 2 * form.margin; height: implicitHeight
        visible: form.popup
        clip: true
        text: form.editor.isTempo ? qsTranslate("TempoPopup", "Tempo") : qsTranslate("TimeSignaturePopup", "Time Signature")
        font: UiMetrics.labelFont(form.editor.controlFont, UiMetrics.captionPixels)
        color: Theme.textSecondary
    }
    Item {
        id: body
        x: form.margin; y: form.margin + (form.popup ? heading.implicitHeight + 8 : 0)
        width: form.width - 2 * form.margin; height: form.editorHeight
        ExpressionField {
            id: number
            objectName: form.editor.isTempo ? "spinTempo" : "spinNumerator"
            Accessible.name: form.editor.isTempo ? qsTranslate("TempoPopup", "Tempo") : qsTranslate("TimeSignaturePopup", "Time Signature")
            width: form.editor.isTempo ? body.width : Math.max(0, Math.round((body.width - form.meterSeparatorWidth) / 2))
            height: UiMetrics.controlHeight
            font: form.editor.controlFont
            formattedValue: form.editor.numberText
            commitValue: text => form.editor.submitNumber(text)
            nextFocusItem: form.editor.isTempo ? tap : denominator
            onStepped: steps => form.editor.stepNumber(steps)
            onConfirmed: if (form.dialog) form.dialog.confirmInput()
        }
        ThemedLabel {
            id: slash
            visible: !form.editor.isTempo
            x: number.width + form.fieldSpacing
            width: implicitWidth; height: UiMetrics.controlHeight
            text: "/"; horizontalAlignment: Qt.AlignHCenter
            clip: true
            font: form.popup ? Qt.font({family: form.editor.controlFont.family, pixelSize: UiMetrics.emphasisPixels, bold: true}) : form.editor.controlFont
            color: form.popup ? Theme.textEmphasis : Theme.textPrimary
        }
        ThemedChoice {
            id: denominator
            objectName: "cbDenominator"
            visible: !form.editor.isTempo
            x: slash.x + slash.width + form.fieldSpacing; width: Math.max(0, body.width - x)
            height: UiMetrics.controlHeight
            model: form.editor.denominators
            currentIndex: form.editor.denominatorIndex
            onActivated: index => form.editor.selectDenominator(index)
            popupType: Basic.Popup.Window
            maximumPopupHeight: Screen.desktopAvailableHeight
            Keys.onReleased: event => {
                if (!popup.visible && !event.isAutoRepeat &&
                    (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                    popup.open()
                    event.accepted = true
                }
            }
            wheelEnabled: false
            font: form.editor.controlFont
            Accessible.name: qsTranslate("TimeSignaturePopup", "Time Signature")
        }
        ThemedTextButton {
            id: tap
            objectName: "btnTapTempo"
            visible: form.editor.isTempo
            y: 34; width: body.width; height: 48
            text: form.editor.tapText
            font: form.popup && form.editor.stable ? Qt.font({family: form.editor.controlFont.family, bold: true, pixelSize: UiMetrics.readoutPixels}) : form.editor.controlFont
            Accessible.name: text
            onPressed: form.editor.recordTap()
            property real progress: 0
            readonly property real requestedProgress: form.editor.tapProgress
            readonly property real animationScale: form.editor.animationScale
            readonly property bool stable: form.editor.stable
            function updateProgress() {
                tapMotion.stop()
                if (!animationScale || progress === requestedProgress) {
                    progress = requestedProgress
                    return
                }
                tapMotion.from = progress
                tapMotion.to = requestedProgress
                tapMotion.duration = Math.round(150 * animationScale)
                tapMotion.start()
            }
            onRequestedProgressChanged: updateProgress()
            onAnimationScaleChanged: if (tapMotion && tapMotion.running) updateProgress()
            NumberAnimation {
                id: tapMotion
                target: tap; property: "progress"
                easing.type: Easing.OutCubic
            }
            Connections {
                target: form.editor
                function onTapReset() {
                    tapMotion.stop()
                    tap.progress = 0
                }
            }
            background: ControlSurface {
                fill: form.popup ? Theme.controlFillDefault : tap.fill
                underlay: !form.popup && tap.enabled && tap.down
                    ? (tap.hovered ? Theme.controlFillHover : Theme.controlFillDefault) : fill
                stroke: tap.visualFocus ? Theme.accentDefault : "transparent"
                Item {
                    width: tap.progress * parent.width; height: parent.height
                    clip: true
                    ControlSurface {
                        width: tap.width; height: tap.height
                        fill: Theme.selectionFill
                        radius: UiMetrics.fieldRadius
                    }
                }
            }
            contentItem: ThemedLabel {
                text: tap.text; font: tap.font; horizontalAlignment: Qt.AlignHCenter
                color: form.popup && tap.stable ? Theme.textAccent : Theme.controlForegroundDefault
            }
        }
        Row {
            id: presets
            visible: !form.editor.isTempo
            y: 36; width: parent.width; height: UiMetrics.controlHeight; spacing: UiMetrics.controlSpacing
            component Preset: ThemedTextButton {
                required property int cell
                required property int beats
                required property int unit
                objectName: "preset" + beats + "_" + unit
                text: beats.toLocaleString(Qt.locale(), "f", 0) + "/" + unit.toLocaleString(Qt.locale(), "f", 0)
                readonly property real cellWidth: (presets.width - 3 * presets.spacing) / 4
                width: Math.round((cell + 1) * cellWidth) - Math.round(cell * cellWidth); height: UiMetrics.controlHeight
                font: form.editor.controlFont
                onClicked: form.editor.selectPreset(beats, unit)
            }
            Preset { id: preset0; cell: 0; beats: 4; unit: 4 }
            Preset { id: preset1; cell: 1; beats: 2; unit: 4 }
            Preset { id: preset2; cell: 2; beats: 3; unit: 4 }
            Preset { id: preset3; cell: 3; beats: 6; unit: 8 }
        }
    }
}
