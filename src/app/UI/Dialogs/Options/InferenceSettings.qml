pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options

OptionsForm {
    id: inferenceForm
    readonly property OptionsCatalog catalog: OptionsCatalog {}
    sections: catalog.bind(4, [
        {rows: {
            inferenceExecutionProvider: {key: Setting.Provider, kind: OptionsForm.Choice},
            inferenceDevice: {key: Setting.Gpu, kind: OptionsForm.Choice,
                help: () => inferenceForm.controller.values.get(Setting.GpuHelp),
                showWhen: () => inferenceForm.controller.values.get(Setting.GpuVisible),
                enableWhen: () => inferenceForm.controller.values.get(Setting.GpuEnabled)},
            inferenceRunVocoderOnCpu: {key: Setting.Vocoder, kind: OptionsForm.Toggle}
        }},
        {rows: {
            inferenceSamplingSteps: {key: Setting.Sampling, kind: OptionsForm.Choice,
                editable: true, min: 1, max: 1000, width: 100},
            inferenceDepth: {key: Setting.Depth, kind: OptionsForm.Range,
                min: 0, max: 1, step: 0.01, decimals: 2},
            inferencePitchSmooth: {key: Setting.Smooth, kind: OptionsForm.Range,
                min: 0, max: 50, step: 1}
        }},
        {rows: {
            inferenceAutoStart: {key: Setting.Automatic, kind: OptionsForm.Toggle},
            inferenceLookahead: {key: Setting.Lookahead, kind: OptionsForm.Range,
                min: 1, max: 60, step: 1}
        }},
        {rows: {
            inferenceSingerCapacity: {key: Setting.Capacity, kind: OptionsForm.Choice},
            inferenceSingerTimeout: {key: Setting.Timeout, kind: OptionsForm.Choice}
        }}
    ])
}
