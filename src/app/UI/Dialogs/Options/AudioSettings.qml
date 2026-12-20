pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options
import DsEditor.Controls

OptionsForm {
    id: audioForm
    readonly property string playheadLabel: qsTranslate("AudioPage", "Playhead behavior")
    readonly property var playheadChoices: settingChoices.get(Setting.Playhead)
    minimumPageWidth: horizontalInsets + labelSpacing + Math.ceil(labelMetrics.advanceWidth(playheadLabel))
        + (playheadChoices.length
           ? controller.choiceWidth(Setting.Playhead, playheadChoices, panel.controlFont) : 0)
    FontMetrics { id: labelMetrics; font: audioForm.labelFont(UiMetrics.labelPixels) }
    function audioLabel(text) { return ControlStyle.mnemonicText(text) }
    sections: [
        {title: qsTranslate("AudioPage", "Audio Driver and Device"), rows: [
            {name: "audioDriver", key: Setting.Driver, kind: OptionsForm.Choice, label: audioLabel(qsTranslate("AudioPage", "Audio d&river"))},
            {name: "audioOutput", key: Setting.Device, label: audioLabel(qsTranslate("AudioPage", "Audio &device")), component: deviceRow},
            {name: "audioBufferSize", key: Setting.Buffer, kind: OptionsForm.Choice, label: audioLabel(qsTranslate("AudioPage", "&Buffer size")), enableWhen: () => audioForm.controller.values.get(Setting.CanSelectBuffer)},
            {name: "audioSampleRate", key: Setting.Rate, kind: OptionsForm.Choice, label: audioLabel(qsTranslate("AudioPage", "&Sample rate")), enableWhen: () => audioForm.controller.values.get(Setting.CanSelectRate)},
            {name: "audioHotPlugMode", key: Setting.HotPlug, kind: OptionsForm.Choice, label: audioLabel(qsTranslate("AudioPage", "&Hot plug notification"))},
            {name: "audioDeviceGain", key: Setting.Gain, kind: OptionsForm.Range, label: audioLabel(qsTranslate("AudioPage", "Device &Gain (dB)")), min: -96, max: 6, decimals: 1, step: 1, special: "-INF", decibels: true, live: true},
            {name: "audioDevicePan", key: Setting.Pan, kind: OptionsForm.Range, label: audioLabel(qsTranslate("AudioPage", "Device &Pan")), min: -100, max: 100, step: 1, live: true}
        ]},
        {title: qsTranslate("AudioPage", "Playback"), rows: [
            {name: "audioPlayheadBehavior", key: Setting.Playhead, kind: OptionsForm.Choice, label: playheadLabel}
        ]},
        {title: qsTranslate("AudioPage", "File Caching"), rows: [
            {name: "audioFileReadAhead", key: Setting.ReadAhead, kind: OptionsForm.Range, spinOnly: true, min: 0, max: 2147483647, step: 1,
             label: audioLabel(qsTranslate("AudioPage", "&File reading buffer size (samples)"))}
        ]}
    ]
    Component {
        id: deviceRow
        Row {
            spacing: UiMetrics.controlSpacing
            SettingsChoice {
                form: audioForm
                setting: ({name: "audioDevice", key: Setting.Device, label: audioForm.audioLabel(qsTranslate("AudioPage", "Audio &device"))})
                enabled: audioForm.controller.values.get(Setting.CanSelectDevice)
            }
            SettingsButton {
                objectName: "audioDeviceTest"
                form: audioForm
                text: qsTranslate("AudioPage", "&Test")
                enabled: audioForm.controller.values.get(Setting.CanTest)
                onClicked: audioForm.controller.trigger(Setting.Test)
            }
            SettingsButton {
                objectName: "audioDeviceControlPanel"
                form: audioForm
                text: qsTranslate("AudioPage", "Control &Panel")
                enabled: audioForm.controller.values.get(Setting.HasControlPanel)
                onClicked: audioForm.controller.trigger(Setting.ControlPanel)
            }
        }
    }
}
