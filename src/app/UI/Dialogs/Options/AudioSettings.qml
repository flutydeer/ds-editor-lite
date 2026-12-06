pragma ComponentBehavior: Bound
import QtQuick

OptionsForm {
    id: audioForm
    readonly property string playheadLabel: qsTranslate("AudioPage", "Playhead behavior")
    minimumPageWidth: horizontalInsets + labelSpacing + Math.ceil(labelMetrics.advanceWidth(playheadLabel))
        + (controller.choices.playhead.length ? controller.choiceWidth("playhead") : 0)
    FontMetrics { id: labelMetrics; font: audioForm.labelFont(13) }
    function audioLabel(text) { return text.replace(/&([^&])/g, "$1") }
    sections: [
        {title: qsTranslate("AudioPage", "Audio Driver and Device"), rows: [
            {name: "audioDriver", key: "driver", kind: "choice", label: audioLabel(qsTranslate("AudioPage", "Audio d&river"))},
            {name: "audioOutput", key: "device", label: audioLabel(qsTranslate("AudioPage", "Audio &device")), component: deviceRow},
            {name: "audioBufferSize", key: "buffer", kind: "choice", label: audioLabel(qsTranslate("AudioPage", "&Buffer size")), enableWhen: () => audioForm.controller.values.canSelectBuffer},
            {name: "audioSampleRate", key: "rate", kind: "choice", label: audioLabel(qsTranslate("AudioPage", "&Sample rate")), enableWhen: () => audioForm.controller.values.canSelectRate},
            {name: "audioHotPlugMode", key: "hotPlug", kind: "choice", label: audioLabel(qsTranslate("AudioPage", "&Hot plug notification"))},
            {name: "audioDeviceGain", key: "gain", kind: "range", label: audioLabel(qsTranslate("AudioPage", "Device &Gain (dB)")), min: -96, max: 6, decimals: 1, step: 1, special: "-INF", decibels: true, live: true},
            {name: "audioDevicePan", key: "pan", kind: "range", label: audioLabel(qsTranslate("AudioPage", "Device &Pan")), min: -100, max: 100, step: 1, live: true}
        ]},
        {title: qsTranslate("AudioPage", "Playback"), rows: [
            {name: "audioPlayheadBehavior", key: "playhead", kind: "choice", label: playheadLabel}
        ]},
        {title: qsTranslate("AudioPage", "File Caching"), rows: [
            {name: "audioFileReadAhead", key: "readAhead", kind: "range", spinOnly: true, min: 0, max: 2147483647, step: 1,
             label: audioLabel(qsTranslate("AudioPage", "&File reading buffer size (samples)"))}
        ]}
    ]
    Component {
        id: deviceRow
        Row {
            spacing: 6
            SettingsChoice {
                form: audioForm
                setting: ({name: "audioDevice", key: "device", label: audioForm.audioLabel(qsTranslate("AudioPage", "Audio &device"))})
                enabled: audioForm.controller.values.canSelectDevice
            }
            SettingsButton {
                objectName: "audioDeviceTest"
                form: audioForm
                text: qsTranslate("AudioPage", "&Test")
                enabled: audioForm.controller.values.canTest
                onClicked: audioForm.controller.trigger("test")
            }
            SettingsButton {
                objectName: "audioDeviceControlPanel"
                form: audioForm
                text: qsTranslate("AudioPage", "Control &Panel")
                enabled: audioForm.controller.values.hasControlPanel
                onClicked: audioForm.controller.trigger("controlPanel")
            }
        }
    }
}
