pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options
import DsEditor.Controls

OptionsForm {
    id: audioForm
    readonly property OptionsCatalog catalog: OptionsCatalog {}
    readonly property string playheadLabel: catalog.row("audioPlayheadBehavior").label
    readonly property var playheadChoices: settingChoices.get(Setting.Playhead)
    minimumPageWidth: horizontalInsets + labelSpacing + Math.ceil(labelMetrics.advanceWidth(playheadLabel))
        + (playheadChoices.length
           ? controller.choiceWidth(Setting.Playhead, playheadChoices, panel.controlFont) : 0)
    FontMetrics { id: labelMetrics; font: audioForm.labelFont(UiMetrics.labelPixels) }
    sections: catalog.bind(2, [
        {rows: {
            audioDriver: {key: Setting.Driver, kind: OptionsForm.Choice},
            audioOutput: {key: Setting.Device, component: deviceRow},
            audioBufferSize: {key: Setting.Buffer, kind: OptionsForm.Choice,
                enableWhen: () => audioForm.controller.values.get(Setting.CanSelectBuffer)},
            audioSampleRate: {key: Setting.Rate, kind: OptionsForm.Choice,
                enableWhen: () => audioForm.controller.values.get(Setting.CanSelectRate)},
            audioHotPlugMode: {key: Setting.HotPlug, kind: OptionsForm.Choice},
            audioDeviceGain: {key: Setting.Gain, kind: OptionsForm.Range, min: -96, max: 6, decimals: 1,
                step: 1, special: "-INF", decibels: true, live: true},
            audioDevicePan: {key: Setting.Pan, kind: OptionsForm.Range, min: -100, max: 100, step: 1, live: true}
        }},
        {rows: {
            audioPlayheadBehavior: {key: Setting.Playhead, kind: OptionsForm.Choice}
        }},
        {rows: {
            audioFileReadAhead: {key: Setting.ReadAhead, kind: OptionsForm.Range, spinOnly: true,
                min: 0, max: 2147483647, step: 1}
        }}
    ])
    Component {
        id: deviceRow
        Row {
            spacing: UiMetrics.controlSpacing
            SettingsChoice {
                form: audioForm
                setting: ({name: "audioDevice", key: Setting.Device,
                           label: audioForm.catalog.row("audioOutput").label})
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
