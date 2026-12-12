#include "DeveloperOption.h"

void DeveloperOption::load(const QJsonObject &object) {
    load_enableDiagnostics(object);
    load_showLogWindow(object);
    load_showTimelineDebugInfo(object);
    load_showClipDebugInfo(object);
    load_logTouchEvents(object);
    load_enablePanelDetach(object);
    load_hideMainMenuInWindow(object);
    load_autoRecoveryRetentionDays(object);
}

void DeveloperOption::save(QJsonObject &object) {
    object = {
        serialize_enableDiagnostics(),
        serialize_showLogWindow(),
        serialize_showTimelineDebugInfo(),
        serialize_showClipDebugInfo(),
        serialize_logTouchEvents(),
        serialize_enablePanelDetach(),
        serialize_hideMainMenuInWindow(),
        serialize_autoRecoveryRetentionDays(),
    };
}
