pragma ComponentBehavior: Bound
import QtQuick

OptionsForm {
    sections: [
        {title: qsTranslate("AppearancePage", "Theme"), rows: [
            {name: "appearanceTheme", key: "theme", kind: "choice", label: qsTranslate("AppearancePage", "Color theme")}
        ]},
        {title: qsTranslate("AppearancePage", "Font"), rows: [
            {name: "appearanceFont", key: "font", kind: "choice", label: qsTranslate("AppearancePage", "Interface font")}
        ]},
        {title: qsTranslate("AppearancePage", "Window"), rows: [
            {name: "appearanceNativeFrame", key: "nativeFrame", kind: "toggle", label: qsTranslate("AppearancePage", "Use native frame"),
             help: qsTranslate("AppearancePage", "App needs a restart to take effect")}
        ]},
        {title: qsTranslate("AppearancePage", "Animation"), rows: [
            {name: "appearanceAnimationEnabled", key: "animation", kind: "toggle", label: qsTranslate("AppearancePage", "Enable animations")},
            {name: "appearanceAnimationTimeScale", key: "duration", kind: "number", label: qsTranslate("AppearancePage", "Duration scale")}
        ]},
        {title: qsTranslate("AppearancePage", "Piano Roll"), rows: [
            {name: "appearanceGhostNotes", key: "ghost", kind: "toggle", label: qsTranslate("AppearancePage", "Show notes from other tracks"),
             help: qsTranslate("AppearancePage", "Displayed as thin bars for reference only")},
            {name: "appearanceShowTimeLane", key: "time", kind: "toggle", label: qsTranslate("AppearancePage", "Show time (s) track")},
            {name: "appearanceShowTempoLane", key: "tempo", kind: "toggle", label: qsTranslate("AppearancePage", "Show tempo track")},
            {name: "appearanceShowMeterLane", key: "meter", kind: "toggle", label: qsTranslate("AppearancePage", "Show time signature track")}
        ]}
    ]
}
