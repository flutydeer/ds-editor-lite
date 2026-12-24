pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Options
import DsEditor.Theme
import "qrc:/ui" as Controls

OptionsForm {
    id: fileDataForm
    readonly property OptionsCatalog catalog: OptionsCatalog {}
    sections: catalog.bind(5, [
        {rows: {
            generalGameDirectory: {key: Setting.GameDirectory, kind: OptionsForm.File},
            generalPitchModelPath: {key: Setting.PitchModelPath, kind: OptionsForm.File}
        }},
        {rows: {
            generalLibreSvipPath: {key: Setting.LibreSvipPath, kind: OptionsForm.File}
        }},
        {rows: {
            generalPackagePaths: {key: Setting.PackagePaths, kind: OptionsForm.Paths, block: true}
        }},
        {rows: {
            generalAutoRecovery: {key: Setting.AutoRecovery, kind: OptionsForm.Toggle},
            developerRecoveryRetention: {key: Setting.AutoRecoveryRetentionDays, kind: OptionsForm.Choice},
            developerRecoveryFolder: {key: Setting.RecoveryFolder, kind: OptionsForm.Action,
                text: qsTranslate("DeveloperPage", "Open Folder...")}
        }},
        {rows: {
            inferenceCacheFolder: {key: Setting.CacheFolder, kind: OptionsForm.Action,
                text: qsTranslate("InferencePage", "Open Directory")},
            inferenceCacheActions: {component: cacheActions}
        }}
    ])
    Component {
        id: cacheActions
        Row {
            spacing: UiMetrics.controlSpacing
            TextEdit {
                id: cacheStats
                objectName: "inferenceCacheStats"
                anchors.verticalCenter: parent.verticalCenter
                text: fileDataForm.controller.values.get(Setting.CacheText)
                readOnly: true
                selectByMouse: true
                Controls.TextEditContext { editor: cacheStats }
                color: Theme.textPrimary
                font: fileDataForm.panel.controlFont
                Accessible.role: Accessible.StaticText
            }
            SettingsButton {
                objectName: "inferenceScanCache"
                form: fileDataForm
                outlined: false
                enabled: fileDataForm.controller.values.get(Setting.CanScan)
                text: qsTranslate("InferencePage", "Refresh")
                onClicked: fileDataForm.controller.trigger(Setting.CacheScan)
            }
            SettingsButton {
                objectName: "inferenceCleanCache"
                form: fileDataForm
                outlined: false
                enabled: fileDataForm.controller.values.get(Setting.CanClean)
                text: qsTranslate("InferencePage", "Clean Up...")
                onClicked: fileDataForm.controller.trigger(Setting.CacheClean)
            }
        }
    }
}
