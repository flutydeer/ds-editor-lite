pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import DsEditor.Options
import "qrc:/ui" as Controls

OptionsForm {
    id: midiForm
    readonly property int valueWidth: 92
    readonly property int parameterSpacing: 14
    readonly property int parameterLabelSpacing: 6
    function parameterColumnWidth(parameter) {
        return valueWidth + 2 * parameterLabelSpacing
            + Math.ceil(parameterMetrics.advanceWidth(parameter.label))
            + Math.ceil(unitMetrics.advanceWidth(parameter.unit))
    }
    minimumPageWidth: horizontalInsets + (parameters.length - 1) * parameterSpacing
        + parameters.reduce((width, parameter) => width + parameterColumnWidth(parameter), 0)
    sections: [
        {title: qsTranslate("MidiPage", "MIDI Input"), rows: [
            {name: "midiDevice", key: "device", kind: "choice", label: qsTranslate("MidiPage", "&Device").replace("&", "")}
        ]},
        {title: qsTranslate("MidiPage", "Synthesizer"), header: synthHeader, rows: [
            {name: "midiSynthesizer", label: qsTranslate("MidiPage", "Synthesizer"), fullWidth: true, component: synthBody}
        ]},
        {title: "", rows: [
            {name: "midiKeyboard", label: "", fullWidth: true, component: preview}
        ]}
    ]
    readonly property var parameters: [
        {name: "midiAttack", key: "attack", min: 0, max: 100, step: 1, defaultValue: 10, label: qsTranslate("MidiPage", "Attack"), unit: "ms"},
        {name: "midiDecay", key: "decay", min: 0, max: 1000, step: 1, defaultValue: 1000, label: qsTranslate("MidiPage", "Decay"), unit: "ms"},
        {name: "midiSustain", key: "sustain", min: 0, max: 100, step: 1, defaultValue: 50, label: qsTranslate("MidiPage", "Sustain"), unit: "%"},
        {name: "midiRelease", key: "release", min: 0, max: 100, step: 1, defaultValue: 50, label: qsTranslate("MidiPage", "Release"), unit: "ms"}
    ]
    FontMetrics { id: parameterMetrics; font: midiForm.labelFont(12) }
    FontMetrics { id: unitMetrics; font: midiForm.labelFont(11) }
    Component {
        id: synthHeader
        Row {
            spacing: 6
            Controls.ScreenLabel {
                height: parent.height
                width: implicitWidth
                text: qsTranslate("MidiPage", "Amplitude")
                font: midiForm.labelFont(12)
                color: midiForm.colors["text.secondary"]
                backgroundColor: midiForm.colors["surface.window"]
                originRoot: midiForm
                rootOrigin: midiForm.screenOrigin
            }
            SettingsRange {
                form: midiForm
                setting: ({key: "amplitude", name: "midiAmplitude", label: qsTranslate("MidiPage", "Amplitude"),
                           min: -96, max: 0, step: 1, decimals: 1, defaultValue: -9, activeStart: -96,
                           special: "-INF", decibels: true, live: true, sliderWidth: 150, spinWidth: midiForm.valueWidth})
            }
            Controls.ScreenLabel {
                height: parent.height
                width: implicitWidth
                text: "dB"
                font: unitMetrics.font
                color: midiForm.colors["text.secondary"]
                backgroundColor: midiForm.colors["surface.window"]
                originRoot: midiForm
                rootOrigin: midiForm.screenOrigin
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
            spacing: 12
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
                        readonly property bool settingsTabStop: true
                        required property var modelData
                        required property int index
                        readonly property real share: (waves.width - 3 * waves.spacing) / 4
                        width: Math.round((index + 1) * share) - Math.round(index * share)
                        height: 61
                        objectName: modelData.name
                        text: modelData.text
                        checkable: true
                        checked: midiForm.controller.values.generator === index
                        onClicked: {
                            midiForm.controller.commit("generator", index)
                            checked = Qt.binding(() => midiForm.controller.values.generator === index)
                        }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: text
                        hoverEnabled: true
                        padding: 0
                        readonly property color fill: midiForm.colors[checked ? "accent.subtle" : pressed ? "control.fill.pressed" : hovered ? "control.fill.hover" : "surface.raised"]
                        background: Controls.ScreenControlShape {
                            radius: 6; fill: wave.fill
                            stroke: midiForm.colors[wave.visualFocus ? "control.border.focus" : wave.checked ? "accent.default" : wave.pressed ? "control.border.pressed" : wave.hovered ? "control.border.hover" : "control.border.default"]
                            originRoot: midiForm; rootOrigin: midiForm.screenOrigin
                        }
                        contentItem: Column {
                            spacing: 4
                            topPadding: Math.floor((wave.height - 22 - 4 - waveLabel.implicitHeight) / 2)
                            Image {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 46; height: 22
                                source: "image://editor-icons/" + wave.modelData.icon + "/46x22/" + midiForm.colors[wave.checked ? "accent.default" : "icon.secondary"].toString().slice(1) + "/" + Screen.devicePixelRatio + "/svg"
                            }
                            Controls.ScreenLabel {
                                id: waveLabel
                                width: parent.width; height: implicitHeight
                                text: wave.text; font: midiForm.labelFont(12)
                                horizontalAlignment: Qt.AlignHCenter
                                color: midiForm.colors["text.secondary"]
                                backgroundColor: Qt.tint(midiForm.colors["surface.panel"], wave.fill)
                                translucentSurface: wave.fill.a < 1
                                originRoot: midiForm; rootOrigin: midiForm.screenOrigin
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
                attack: midiForm.controller.values.attack
                decay: midiForm.controller.values.decay
                sustain: midiForm.controller.values.sustain / 100
                release: midiForm.controller.values.release
                onAttackChanged: if (attack !== midiForm.controller.values.attack) midiForm.controller.preview("attack", attack)
                onDecayChanged: if (decay !== midiForm.controller.values.decay) midiForm.controller.preview("decay", decay)
                onSustainChanged: if (Math.round(sustain * 100) !== midiForm.controller.values.sustain) midiForm.controller.preview("sustain", Math.round(sustain * 100))
                onReleaseChanged: if (release !== midiForm.controller.values.release) midiForm.controller.preview("release", release)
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
                spacing: midiForm.parameterSpacing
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
                            spinEndMargin: unit.implicitWidth + midiForm.parameterLabelSpacing
                            setting: Object.assign({}, column.modelData, {
                                stacked: true, spinWidth: midiForm.valueWidth, live: true
                            })
                        }
                        Controls.ScreenLabel {
                            width: Math.max(0, parent.width - field.spinEndMargin - midiForm.valueWidth
                                            - midiForm.parameterLabelSpacing)
                            height: 28
                            text: column.modelData.label; font: midiForm.labelFont(12)
                            color: midiForm.colors["text.secondary"]; backgroundColor: midiForm.colors["surface.panel"]
                            originRoot: midiForm; rootOrigin: midiForm.screenOrigin
                        }
                        Controls.ScreenLabel {
                            id: unit
                            anchors.right: parent.right
                            width: implicitWidth; height: 28
                            text: column.modelData.unit; font: unitMetrics.font
                            color: midiForm.colors["text.secondary"]; backgroundColor: midiForm.colors["surface.panel"]
                            originRoot: midiForm; rootOrigin: midiForm.screenOrigin
                        }
                    }
                }
            }
        }
    }
    Component {
        id: preview
        Item {
            implicitHeight: keyboardArea.implicitHeight
            Flickable {
                id: keyboardArea
                objectName: "midiPreviewKeyboardScroll"
                readonly property real visibleWidth: Math.max(0, midiForm.viewportWidth - midiForm.horizontalInsets)
                // Center the bed in the card while keeping its right edge in the visible page.
                width: visibleWidth < bed.width ? visibleWidth
                                                : Math.min(parent.width, 2 * visibleWidth - bed.width)
                height: implicitHeight
                implicitHeight: bed.height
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
                Basic.ScrollBar.horizontal: SettingsHorizontalScrollBar {
                    id: keyboardBar
                    colors: midiForm.colors
                    policy: keyboardArea.contentWidth > keyboardArea.width ? Basic.ScrollBar.AlwaysOn
                                                                          : Basic.ScrollBar.AlwaysOff
                    // Keep the keys playable up to the visible scroll track.
                    containmentMask: Item {
                        y: keyboardBar.topPadding
                        width: keyboardBar.width
                        height: keyboardBar.height - y
                    }
                }
            }
        }
    }
}
