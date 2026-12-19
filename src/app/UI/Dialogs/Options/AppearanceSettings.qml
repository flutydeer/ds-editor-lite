pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options

OptionsForm {
    id: form
    sections: [
        {title: qsTranslate("AppearancePage", "Theme"), rows: [
            {name: "appearanceTheme", key: Setting.Theme, kind: OptionsForm.Choice, label: qsTranslate("AppearancePage", "Color theme")}
        ]},
        {title: qsTranslate("AppearancePage", "Font"), rows: [
            {name: "appearanceFont", key: Setting.Font, kind: OptionsForm.Choice, label: qsTranslate("AppearancePage", "Interface font")}
        ]},
        {title: qsTranslate("AppearancePage", "Window"), rows: [
            {name: "appearanceNativeFrame", key: Setting.NativeFrame, kind: OptionsForm.Toggle, label: qsTranslate("AppearancePage", "Use native frame"),
             help: qsTranslate("AppearancePage", "App needs a restart to take effect")},
            {name: "appearanceGraphicsBackend", key: Setting.GraphicsBackend, kind: OptionsForm.Choice, label: qsTranslate("AppearancePage", "Graphics rendering backend"),
             help: () => form.settingValues.get(Setting.GraphicsBackendHelp),
             enableWhen: () => form.settingValues.get(Setting.GraphicsBackendEditable)}
        ]},
        {title: qsTranslate("AppearancePage", "Animation"), rows: [
            {name: "appearanceAnimationEnabled", key: Setting.Animation, kind: OptionsForm.Toggle, label: qsTranslate("AppearancePage", "Enable animations")},
            {name: "appearanceAnimationTimeScale", key: Setting.Duration, kind: OptionsForm.Number, label: qsTranslate("AppearancePage", "Duration scale")}
        ]},
        {title: qsTranslate("AppearancePage", "Piano Roll"), rows: [
            {name: "appearanceGhostNotes", key: Setting.Ghost, kind: OptionsForm.Toggle, label: qsTranslate("AppearancePage", "Show notes from other tracks"),
             help: qsTranslate("AppearancePage", "Displayed as thin bars for reference only")},
            {name: "appearanceShowTimeLane", key: Setting.Time, kind: OptionsForm.Toggle, label: qsTranslate("AppearancePage", "Show time (s) track")},
            {name: "appearanceShowTempoLane", key: Setting.Tempo, kind: OptionsForm.Toggle, label: qsTranslate("AppearancePage", "Show tempo track")},
            {name: "appearanceShowMeterLane", key: Setting.Meter, kind: OptionsForm.Toggle, label: qsTranslate("AppearancePage", "Show time signature track")}
        ]}
    ]
}
