#ifndef APPOPTIONSGLOBAL_H
#define APPOPTIONSGLOBAL_H

namespace AppOptionsGlobal {
    enum class ProjectWindowMode { Ask, CurrentWindow, NewWindow };

    inline constexpr int defaultRecoveryRetentionDays = 30;

    struct DeveloperSettings {
        bool enableDiagnostics = false;
        bool showLogWindow = false;
        bool showTimelineDebugInfo = false;
        bool showClipDebugInfo = false;
        bool logTouchEvents = false;
        bool enablePanelDetach = false;
        bool hideMainMenuInWindow = false;
        // Zero keeps backups until the storage quota is reached.
        int autoRecoveryRetentionDays = defaultRecoveryRetentionDays;

        friend bool operator==(const DeveloperSettings &, const DeveloperSettings &) = default;
    };

    struct DeveloperSwitch {
        const char *key;
        bool DeveloperSettings::*field;
    };

    inline constexpr DeveloperSwitch developerSwitches[] = {
        {"enableDiagnostics", &DeveloperSettings::enableDiagnostics},
        {"showLogWindow", &DeveloperSettings::showLogWindow},
        {"showTimelineDebugInfo", &DeveloperSettings::showTimelineDebugInfo},
        {"showClipDebugInfo", &DeveloperSettings::showClipDebugInfo},
        {"logTouchEvents", &DeveloperSettings::logTouchEvents},
        {"enablePanelDetach", &DeveloperSettings::enablePanelDetach},
        {"hideMainMenuInWindow", &DeveloperSettings::hideMainMenuInWindow},
    };
    inline constexpr auto retentionKey = "autoRecoveryRetentionDays";

    enum Option {
        All,
        General,
        Audio,
        Midi,
        Appearance,
        Inference,
        Automation,
        DeveloperOptions,

        // Hidden options
        G2pLanguage,
        FillLyric,
        Window,
        // PreviewFunctions,
    };
};

#endif // APPOPTIONSGLOBAL_H
