pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options

OptionsForm {
    sections: [
        {title: qsTranslate("GeneralPage", "Application"), rows: [
            {name: "generalUiLanguage", key: Setting.UiLanguage, kind: OptionsForm.Choice, label: qsTranslate("GeneralPage", "UI Language"),
             help: qsTranslate("GeneralPage", "Language used by the application interface")},
            {name: "projectWindowMode", key: Setting.ProjectWindow, kind: OptionsForm.Choice, label: qsTranslate("GeneralPage", "When creating or opening a project")}
        ]},
        {title: qsTranslate("GeneralPage", "Pen and Touch"), rows: [
            {name: "generalDrawWithFinger", key: Setting.FingerDraw, kind: OptionsForm.Toggle, label: qsTranslate("GeneralPage", "Draw parameters with finger"),
             help: qsTranslate("GeneralPage", "When off, a finger on the parameter panel or the piano roll's pitch tools only scrolls the timeline. Pen and mouse are unaffected.")}
        ]},
        {title: qsTranslate("GeneralPage", "Singing"), rows: [
            {name: "generalSingingLanguage", key: Setting.SingingLanguage, kind: OptionsForm.Choice, label: qsTranslate("GeneralPage", "New Note Language"),
             help: qsTranslate("GeneralPage", "Preselected for notes created in the piano roll and when importing. It is not applied to existing notes, and a note stays unspecified when its singer cannot use it.")},
            {name: "generalDefaultLyric", key: Setting.Lyric, kind: OptionsForm.Text, label: qsTranslate("GeneralPage", "Default Lyric"),
             help: qsTranslate("GeneralPage", "Placeholder lyric for new notes in the selected language.")}
        ]},
        {title: qsTranslate("GeneralPage", "Package Search Paths (needs restart)"), rows: [
            {name: "generalPackagePaths", key: Setting.PackagePaths, kind: OptionsForm.Paths, fullWidth: true,
             label: qsTranslate("GeneralPage", "Package Search Paths (needs restart)")}
        ]},
        {title: qsTranslate("GeneralPage", "Model"), rows: [
            {name: "generalGameDirectory", key: Setting.GameDirectory, kind: OptionsForm.File, label: qsTranslate("GeneralPage", "Game Model Dir")},
            {name: "generalPitchModelPath", key: Setting.PitchModelPath, kind: OptionsForm.File, label: qsTranslate("GeneralPage", "Rmvpe Model Path")},
            {name: "generalLibreSvipPath", key: Setting.LibreSvipPath, kind: OptionsForm.File, label: qsTranslate("GeneralPage", "LibreSVIP Path")}
        ]},
        {title: qsTranslate("GeneralPage", "Recovery"), rows: [
            {name: "generalAutoRecovery", key: Setting.AutoRecovery, kind: OptionsForm.Toggle, label: qsTranslate("GeneralPage", "Enable automatic recovery"),
             help: qsTranslate("GeneralPage", "Unsaved changes are backed up periodically and can be restored after the application closes unexpectedly.")}
        ]}
    ]
}
