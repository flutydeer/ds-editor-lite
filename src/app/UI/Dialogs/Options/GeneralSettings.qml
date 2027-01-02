pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options

OptionsForm {
    id: form
    readonly property OptionsCatalog catalog: OptionsCatalog {}
    sections: catalog.bind(0, [
        {rows: {
            generalUiLanguage: {key: Setting.UiLanguage, kind: OptionsForm.Choice},
            appearanceFont: {key: Setting.Font, kind: OptionsForm.Choice}
        }},
        {rows: {
            appearanceTheme: {
                key: Setting.Theme, kind: OptionsForm.Choice, fullWidth: true,
                component: themeSelector
            },
            appearanceThemeMode: {key: Setting.ThemeMode, kind: OptionsForm.Choice}
        }},
        {rows: {
            projectWindowMode: {key: Setting.ProjectWindow, kind: OptionsForm.Choice},
            appearanceNativeFrame: {key: Setting.NativeFrame, kind: OptionsForm.Toggle},
            appearanceGraphicsBackend: {
                key: Setting.GraphicsBackend, kind: OptionsForm.Choice,
                help: () => form.settingValues.get(Setting.GraphicsBackendHelp),
                enableWhen: () => form.settingValues.get(Setting.GraphicsBackendEditable)
            }
        }},
        {rows: {
            appearanceAnimationEnabled: {key: Setting.Animation, kind: OptionsForm.Toggle},
            appearanceAnimationTimeScale: {key: Setting.Duration, kind: OptionsForm.Number}
        }},
        {rows: {
            dspxParamSemantics: {key: Setting.DspxParamSemantics, kind: OptionsForm.Choice},
            dspxParamAutoDetect: {key: Setting.DspxParamAutoDetect, kind: OptionsForm.Toggle}
        }}
    ])
    Component {
        id: themeSelector
        ThemeSelector {
            form: form
            setting: ({name: "appearanceTheme", key: Setting.Theme,
                       label: form.catalog.row("appearanceTheme").label})
        }
    }
}
