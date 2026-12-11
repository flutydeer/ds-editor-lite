#ifndef DEVELOPEROPTION_H
#define DEVELOPEROPTION_H

#include "Model/AppOptions/IOption.h"
#include <lite/ADT/Property.h>

class DeveloperOption final : public IOption {
public:
    enum class EditorRenderBackend { Legacy, RhiExperimental };

    explicit DeveloperOption() : IOption("developer") {};

    void load(const QJsonObject &object) override;
    void save(QJsonObject &object) override;

    LITE_OPTION_ITEM(bool, enableDiagnostics, false)
    LITE_OPTION_ITEM(bool, showLogWindow, false)
    LITE_OPTION_ITEM(bool, showTimelineDebugInfo, false)
    LITE_OPTION_ITEM(bool, showClipDebugInfo, false)
    LITE_OPTION_ITEM(bool, logTouchEvents, false)
    LITE_OPTION_ITEM(bool, enablePanelDetach, false)
    // Hides the in-window main menu bar so the title bar chrome of a platform
    // that owns the menu bar (macOS) can be inspected everywhere.
    LITE_OPTION_ITEM(bool, hideMainMenuInWindow, false)
    // How long an unhandled recovery backup is kept before the scan reclaims it. Zero keeps them
    // until the size quota does.
    LITE_OPTION_ITEM(int, autoRecoveryRetentionDays, 30)

public:
    EditorRenderBackend editorRenderBackend = EditorRenderBackend::Legacy;

    [[nodiscard]] static QString editorRenderBackendToString(EditorRenderBackend backend);
    [[nodiscard]] static EditorRenderBackend editorRenderBackendFromString(const QString &value);
};


#endif // DEVELOPEROPTION_H
