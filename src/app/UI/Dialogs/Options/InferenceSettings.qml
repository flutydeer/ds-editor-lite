pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui" as Controls

OptionsForm {
    id: inferenceForm
    sections: [
        {title: qsTranslate("InferencePage", "Device"), rows: [
            {name: "inferenceExecutionProvider", key: "provider", kind: "choice",
             label: qsTranslate("InferencePage", "Execution Provider"), help: qsTranslate("InferencePage", "App needs a restart to take effect")},
            {name: "inferenceDevice", key: "gpu", kind: "choice", label: qsTranslate("InferencePage", "GPU"),
             help: () => inferenceForm.controller.values.gpuHelp, showWhen: () => inferenceForm.controller.values.gpuVisible,
             enableWhen: () => inferenceForm.controller.values.gpuEnabled}
        ]},
        {title: qsTranslate("InferencePage", "Render"), rows: [
            {name: "inferenceSamplingSteps", key: "sampling", kind: "choice", label: qsTranslate("InferencePage", "Sampling Steps"),
             editable: true, min: 1, max: 1000, width: 100},
            {name: "inferenceDepth", key: "depth", kind: "range", label: qsTranslate("InferencePage", "Depth"),
             min: 0, max: 1, step: 0.01, decimals: 2},
            {name: "inferenceRunVocoderOnCpu", key: "vocoder", kind: "toggle", label: qsTranslate("InferencePage", "Run Vocoder on CPU"),
             help: qsTranslate("InferencePage", "For compatibility with legacy vocoders")},
            {name: "inferenceAutoStart", key: "automatic", kind: "toggle", label: qsTranslate("InferencePage", "Auto Start Infer")},
            {name: "inferenceLookahead", key: "lookahead", kind: "range", label: qsTranslate("InferencePage", "Playback Lookahead Window"),
             min: 1, max: 60, step: 1, help: qsTranslate("InferencePage", "Only infer pieces within the lookahead window ahead of the playhead. Effective when Auto Start Infer is off")},
            {name: "inferencePitchSmooth", key: "smooth", kind: "range", label: qsTranslate("InferencePage", "Pitch Smooth Kernel Size"),
             min: 0, max: 50, step: 1, help: qsTranslate("InferencePage", "Smooth the pitch curve with a sinusoidal kernel")}
        ]},
        {title: qsTranslate("InferencePage", "Singer Session Retention"), rows: [
            {name: "inferenceSingerCapacity", key: "capacity", kind: "choice", label: qsTranslate("InferencePage", "Capacity"),
             help: qsTranslate("InferencePage", "Maximum number of selected singers kept ready")},
            {name: "inferenceSingerTimeout", key: "timeout", kind: "choice", label: qsTranslate("InferencePage", "Idle Timeout"),
             help: qsTranslate("InferencePage", "Release an unused selected singer after this duration")}
        ]},
        {title: qsTranslate("InferencePage", "Cache"), rows: [
            {name: "inferenceCacheFolder", key: "cacheFolder", kind: "action", label: qsTranslate("InferencePage", "Cache Directory"),
             text: qsTranslate("InferencePage", "Open Folder...")},
            {name: "inferenceCacheActions", label: qsTranslate("InferencePage", "Cache Size"), component: cacheActions}
        ]}
    ]
    Component {
        id: cacheActions
        Row {
            spacing: 6
            TextEdit {
                id: cacheStats
                objectName: "inferenceCacheStats"
                anchors.verticalCenter: parent.verticalCenter
                text: inferenceForm.controller.values.cacheText
                readOnly: true
                selectByMouse: true
                Controls.TextEditContext { editor: cacheStats }
                color: inferenceForm.colors["text.primary"]
                font: inferenceForm.panel.controlFont
                renderType: Text.NativeRendering
                Accessible.role: Accessible.StaticText
            }
            SettingsButton {
                objectName: "inferenceScanCache"
                form: inferenceForm
                outlined: false
                enabled: inferenceForm.controller.values.canScan
                text: qsTranslate("InferencePage", "Refresh")
                onClicked: inferenceForm.controller.trigger("cacheScan")
            }
            SettingsButton {
                objectName: "inferenceCleanCache"
                form: inferenceForm
                outlined: false
                enabled: inferenceForm.controller.values.canClean
                text: qsTranslate("InferencePage", "Clean Up...")
                onClicked: inferenceForm.controller.trigger("cacheClean")
            }
        }
    }
}
