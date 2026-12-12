#ifndef DEVELOPEROPTION_H
#define DEVELOPEROPTION_H

#include "Global/AppOptionsGlobal.h"
#include "Global/SettingKey.h"
#include "Model/AppOptions/IOption.h"

class DeveloperOption final : public IOption {
public:
    DeveloperOption() : IOption("developer") {}

    void load(const QJsonObject &object) override;
    void save(QJsonObject &object) override;

    using Settings = AppOptionsGlobal::DeveloperSettings;
    struct Switch {
        Setting::Key key;
        const char *jsonKey;
        bool Settings::*field;
    };
    static constexpr Switch switches[] = {
        {Setting::Key::EnableDiagnostics, "enableDiagnostics", &Settings::enableDiagnostics},
        {Setting::Key::ShowLogWindow, "showLogWindow", &Settings::showLogWindow},
        {Setting::Key::ShowTimelineDebugInfo, "showTimelineDebugInfo", &Settings::showTimelineDebugInfo},
        {Setting::Key::ShowClipDebugInfo, "showClipDebugInfo", &Settings::showClipDebugInfo},
        {Setting::Key::LogTouchEvents, "logTouchEvents", &Settings::logTouchEvents},
        {Setting::Key::EnablePanelDetach, "enablePanelDetach", &Settings::enablePanelDetach},
        {Setting::Key::HideMainMenuInWindow, "hideMainMenuInWindow", &Settings::hideMainMenuInWindow},
    };
    Settings settings;
};

#endif // DEVELOPEROPTION_H
