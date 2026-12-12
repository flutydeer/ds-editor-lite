pragma ComponentBehavior: Bound
import QtQuick

OptionsForm {
    sections: [
        {title: qsTranslate("GeneralPage", "Application"), rows: [
            {name: "generalUiLanguage", key: "uiLanguage", kind: "choice", label: qsTranslate("GeneralPage", "UI Language"),
             help: qsTranslate("GeneralPage", "Language used by the application interface")},
            {name: "projectWindowMode", key: "projectWindow", kind: "choice", label: qsTranslate("GeneralPage", "When creating or opening a project")}
        ]},
        {title: qsTranslate("GeneralPage", "Pen and Touch"), rows: [
            {name: "generalDrawWithFinger", key: "fingerDraw", kind: "toggle", label: qsTranslate("GeneralPage", "Draw parameters with finger"),
             help: qsTranslate("GeneralPage", "When off, a finger on the parameter panel or the piano roll's pitch tools only scrolls the timeline. Pen and mouse are unaffected.")}
        ]},
        {title: qsTranslate("GeneralPage", "Singing"), rows: [
            {name: "generalSingingLanguage", key: "singingLanguage", kind: "choice", label: qsTranslate("GeneralPage", "New Note Language"),
             help: qsTranslate("GeneralPage", "Preselected for notes created in the piano roll and when importing. It is not applied to existing notes, and a note stays unspecified when its singer cannot use it.")},
            {name: "generalDefaultLyric", key: "lyric", kind: "text", label: qsTranslate("GeneralPage", "Default Lyric"),
             help: qsTranslate("GeneralPage", "Placeholder lyric for new notes in the selected language.")}
        ]},
        {title: qsTranslate("GeneralPage", "Package Search Paths (needs restart)"), rows: [
            {name: "generalPackagePaths", key: "packagePaths", kind: "paths", fullWidth: true,
             label: qsTranslate("GeneralPage", "Package Search Paths (needs restart)")}
        ]},
        {title: qsTranslate("GeneralPage", "Model"), rows: [
            {name: "generalGameDirectory", key: "gameDirectory", kind: "file", label: qsTranslate("GeneralPage", "Game Model Dir")},
            {name: "generalPitchModelPath", key: "pitchModelPath", kind: "file", label: qsTranslate("GeneralPage", "Rmvpe Model Path")},
            {name: "generalLibreSvipPath", key: "libreSvipPath", kind: "file", label: qsTranslate("GeneralPage", "LibreSVIP Path")}
        ]},
        {title: qsTranslate("GeneralPage", "Recovery"), rows: [
            {name: "generalAutoRecovery", key: "autoRecovery", kind: "toggle", label: qsTranslate("GeneralPage", "Enable automatic recovery"),
             help: qsTranslate("GeneralPage", "Unsaved changes are backed up periodically and can be restored after the application closes unexpectedly.")}
        ]}
    ]
}
