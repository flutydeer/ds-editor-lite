pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import DsEditor.Options
import "qrc:/ui" as Controls

OptionsForm {
    id: midiForm
    readonly property int valueWidth: 92
    function parameterColumnWidth(parameter) {
        return valueWidth + 2 * labelSpacing
            + Math.ceil(parameterMetrics.advanceWidth(parameter.label))
            + Math.ceil(unitMetrics.advanceWidth(parameter.unit))
    }
    readonly property int parameterWidths: parameters.reduce(
        (width, parameter) => width + parameterColumnWidth(parameter), 0)
    readonly property int columnGaps: parameters.length - 1
    minimumPageWidth: horizontalInsets + parameterWidths + columnGaps * labelSpacing
    sections: [
        {title: qsTranslate("MidiPage", "MIDI Input"), rows: [
            {name: "midiDevice", key: Setting.Device, kind: OptionsForm.Choice,
             label: ControlStyle.mnemonicText(qsTranslate("MidiPage", "&Device"))}
        ]},
        {title: qsTranslate("MidiPage", "Synthesizer"), header: synthHeader, rows: [
            {name: "midiSynthesizer", label: qsTranslate("MidiPage", "Synthesizer"), fullWidth: true, component: synthBody}
        ]},
        {title: "", rows: [
            {name: "midiKeyboard", label: "", fullWidth: true, component: preview}
        ]}
    ]
    readonly property var parameters: [
        {name: "midiAttack", key: Setting.Attack, min: 0, max: 100, step: 1, defaultValue: 10, label: qsTranslate("MidiPage", "Attack"), unit: "ms"},
        {name: "midiDecay", key: Setting.Decay, min: 0, max: 1000, step: 1, defaultValue: 1000, label: qsTranslate("MidiPage", "Decay"), unit: "ms"},
        {name: "midiSustain", key: Setting.Sustain, min: 0, max: 100, step: 1, defaultValue: 50, label: qsTranslate("MidiPage", "Sustain"), unit: "%"},
        {name: "midiRelease", key: Setting.Release, min: 0, max: 100, step: 1, defaultValue: 50, label: qsTranslate("MidiPage", "Release"), unit: "ms"}
    ]
    FontMetrics { id: parameterMetrics; font: midiForm.labelFont(UiMetrics.captionPixels) }
    FontMetrics { id: unitMetrics; font: midiForm.labelFont(UiMetrics.unitPixels) }
    Component {
        id: synthHeader
        Row {
            spacing: UiMetrics.controlSpacing
            Controls.ThemedLabel {
                height: parent.height
                width: implicitWidth
                text: qsTranslate("MidiPage", "Amplitude")
                font: midiForm.labelFont(UiMetrics.captionPixels)
                color: Theme.textSecondary
            }
            SettingsRange {
                form: midiForm
                setting: ({key: Setting.Amplitude, name: "midiAmplitude", label: qsTranslate("MidiPage", "Amplitude"),
                           min: -96, max: 0, step: 1, decimals: 1, defaultValue: -9, activeStart: -96,
                           special: "-INF", decibels: true, live: true, sliderWidth: 150, spinWidth: midiForm.valueWidth})
            }
            Controls.ThemedLabel {
                height: parent.height
                width: implicitWidth
                text: "dB"
                font: unitMetrics.font
                color: Theme.textSecondary
            }
            SettingsIconButton {
                form: midiForm
                objectName: "midiSynthReset"
                label: qsTranslate("MidiPage", "Restore defaults")
                glyph: "arrow_undo_16_regular"
                width: 26
                height: 26
                onClicked: midiForm.controller.resetSynthesizer()
            }
        }
    }
    Component {
        id: synthBody
        Column {
            id: editor
            spacing: UiMetrics.sectionSpacing
            Row {
                id: waves
                width: parent.width
                spacing: 8
                Repeater {
                    model: [
                        {name: "midiWaveSine", icon: "wave_sine", text: qsTranslate("MidiPage", "Sine wave")},
                        {name: "midiWaveSquare", icon: "wave_square", text: qsTranslate("MidiPage", "Square wave")},
                        {name: "midiWaveTriangle", icon: "wave_triangle", text: qsTranslate("MidiPage", "Triangle Wave")},
                        {name: "midiWaveSawtooth", icon: "wave_sawtooth", text: qsTranslate("MidiPage", "Sawtooth wave")}
                    ]
                    delegate: Basic.Button {
                        id: wave
                        DialogFocus.tabStop: true
                        required property var modelData
                        required property int index
                        readonly property real share: (waves.width - 3 * waves.spacing) / 4
                        width: Math.round((index + 1) * share) - Math.round(index * share)
                        height: 61
                        objectName: modelData.name
                        text: modelData.text
                        checked: midiForm.controller.values.get(Setting.Generator) === index
                        onClicked: midiForm.controller.commit(Setting.Generator, index)
                        Accessible.checkable: true
                        Accessible.checked: checked
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: text
                        hoverEnabled: true
                        padding: 0
                        readonly property color fill: checked ? Theme.accentSubtle : pressed ? Theme.controlFillPressed : hovered ? Theme.controlFillHover : Theme.surfaceRaised
                        background: Controls.ControlSurface {
                            radius: UiMetrics.itemRadius; fill: wave.fill
                            stroke: wave.visualFocus ? Theme.controlBorderFocus : wave.checked ? Theme.accentDefault : wave.pressed ? Theme.controlBorderPressed : wave.hovered ? Theme.controlBorderHover : Theme.controlBorderDefault
                        }
                        contentItem: Column {
                            spacing: UiMetrics.tightSpacing
                            topPadding: Math.floor((wave.height - waveIcon.height - spacing - waveLabel.implicitHeight) / 2)
                            Controls.EditorIcon {
                                id: waveIcon
                                anchors.horizontalCenter: parent.horizontalCenter
                                implicitWidth: 46
                                implicitHeight: 22
                                glyph: wave.modelData.icon
                                tint: wave.checked ? Theme.accentDefault : Theme.iconSecondary
                            }
                            Controls.ThemedLabel {
                                id: waveLabel
                                width: parent.width; height: implicitHeight
                                text: wave.text; font: midiForm.labelFont(UiMetrics.captionPixels)
                                horizontalAlignment: Qt.AlignHCenter
                                color: Theme.textSecondary
                            }
                        }
                    }
                }
            }
            EnvelopeCurve {
                id: curve
                objectName: "midiEnvelopeView"
                width: parent.width
                height: implicitHeight
                attack: midiForm.controller.values.get(Setting.Attack)
                decay: midiForm.controller.values.get(Setting.Decay)
                sustain: midiForm.controller.values.get(Setting.Sustain) / 100
                release: midiForm.controller.values.get(Setting.Release)
                // Keep the curve texture intact while the playheads move and fade.
                readonly property var dots: voiceDots
                Repeater {
                    model: curve.dots.length
                    delegate: Shape {
                        required property int index
                        readonly property var dot: curve.dots[index]
                        x: (dot?.center.x ?? 0) - width / 2
                        y: (dot?.center.y ?? 0) - height / 2
                        opacity: dot?.opacity ?? 0
                        width: 11
                        height: width
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            fillColor: Theme.accentDefault
                            strokeColor: Theme.surfacePanel
                            strokeWidth: 1.5
                            PathAngleArc {
                                centerX: 5.5
                                centerY: 5.5
                                radiusX: 4.5
                                radiusY: radiusX
                                sweepAngle: 360
                            }
                        }
                    }
                }
                onAttackChanged: if (attack !== midiForm.controller.values.get(Setting.Attack)) midiForm.controller.preview(Setting.Attack, attack)
                onDecayChanged: if (decay !== midiForm.controller.values.get(Setting.Decay)) midiForm.controller.preview(Setting.Decay, decay)
                onSustainChanged: if (Math.round(sustain * 100) !== midiForm.controller.values.get(Setting.Sustain)) midiForm.controller.preview(Setting.Sustain, Math.round(sustain * 100))
                onReleaseChanged: if (release !== midiForm.controller.values.get(Setting.Release)) midiForm.controller.preview(Setting.Release, release)
                Connections {
                    target: midiForm.controller
                    function onNoteStarted(key) { curve.noteOn(key) }
                    function onNoteReleased(key) { curve.noteOff(key) }
                    function onAllNotesReleased() { curve.allNotesOff() }
                }
            }
            RowLayout {
                id: values
                width: parent.width
                // Give up extra column spacing before scrolling the entire page.
                spacing: Math.max(midiForm.labelSpacing, Math.min(14,
                    Math.floor((width - midiForm.parameterWidths) / midiForm.columnGaps)))
                Repeater {
                    model: midiForm.parameters
                    delegate: Item {
                        id: column
                        required property var modelData
                        implicitWidth: midiForm.parameterColumnWidth(modelData)
                        implicitHeight: field.implicitHeight
                        Layout.minimumWidth: implicitWidth
                        Layout.fillWidth: true
                        Layout.horizontalStretchFactor: 1
                        SettingsRange {
                            id: field
                            width: parent.width
                            form: midiForm
                            spinEndMargin: unit.implicitWidth + midiForm.labelSpacing
                            setting: Object.assign({}, column.modelData, {
                                stacked: true, spinWidth: midiForm.valueWidth, live: true
                            })
                        }
                        Controls.ThemedLabel {
                            width: Math.max(0, parent.width - field.spinEndMargin - midiForm.valueWidth
                                            - midiForm.labelSpacing)
                            height: UiMetrics.controlHeight
                            text: column.modelData.label; font: midiForm.labelFont(UiMetrics.captionPixels)
                            color: Theme.textSecondary
                        }
                        Controls.ThemedLabel {
                            id: unit
                            anchors.right: parent.right
                            width: implicitWidth; height: UiMetrics.controlHeight
                            text: column.modelData.unit; font: unitMetrics.font
                            color: Theme.textSecondary
                        }
                    }
                }
            }
        }
    }
    Component {
        id: preview
        Item {
            implicitHeight: keyboardArea.height + horizontal.gutter
            Flickable {
                id: keyboardArea
                objectName: "midiPreviewKeyboardScroll"
                readonly property real visibleWidth: Math.max(0, midiForm.viewportWidth - midiForm.horizontalInsets)
                // Center the bed in the card while keeping its right edge in the visible page.
                width: visibleWidth < bed.width ? visibleWidth
                                                : Math.min(parent.width, 2 * visibleWidth - bed.width)
                height: bed.height
                contentWidth: bed.width
                contentHeight: height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.HorizontalFlick
                Item {
                    id: bed
                    x: Math.max(0, Math.floor((keyboardArea.width - width) / 2))
                    width: implicitWidth
                    height: implicitHeight
                    Component.onCompleted: midiForm.controller.attachKeyboard(bed)
                }
                Basic.ScrollBar.horizontal: Controls.ScrollAreaBar {
                    id: horizontal
                    viewport: keyboardArea
                    needed: keyboardArea.contentWidth > keyboardArea.width
                }
            }
        }
    }
}
