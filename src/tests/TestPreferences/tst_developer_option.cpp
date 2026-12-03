#include "tst_preferences.h"

#include "Model/AppOptions/Options/DeveloperOption.h"

#include <QtTest/QTest>

void PreferencesTests::developerSettingsLoadEarlierRendererPreferences() {
    const auto renderer = QStringLiteral("editorRenderBackend");
    for (const auto &stored : {QStringLiteral("legacy"), QStringLiteral("rhi-experimental")}) {
        DeveloperOption option;
        option.load({{renderer, stored}, {QStringLiteral("logTouchEvents"), true}});
        QVERIFY(option.logTouchEvents);
        option.enableDiagnostics = true;
        const auto saved = option.value();
        QVERIFY(!saved.contains(renderer));
        DeveloperOption reopened;
        reopened.load(saved);
        QVERIFY(reopened.logTouchEvents);
        QVERIFY(reopened.enableDiagnostics);
    }
}
