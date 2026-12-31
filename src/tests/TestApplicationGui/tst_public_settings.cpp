#include "tst_application_gui.h"
#include "UI/Utils/QuickMenu.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/FileWriteBlocker.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/Public/PublicAutomationRegistry.h"
#include "Model/AppOptions/AppOptions.h"
#include "Utils/UiLanguageManager.h"

#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include "UI/Utils/QuickMenu.h"
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyleHints>
#include <QtTest/QTest>

void ApplicationGuiTests::publicUiSettingsPersistAndRollback_data() {
    QTest::addColumn<bool>("theme");
    QTest::newRow("theme") << true;
    QTest::newRow("ui-language") << false;
}

void ApplicationGuiTests::publicUiSettingsPersistAndRollback() {
    QFETCH(bool, theme);
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    UiLanguageManager languageManager;
    auto *themes = ThemeManager::instance();
    const auto restoreSettings = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateTheme(
            {}, {.themeId = original.get().appearance.themeId,
                 .themeMode = original.get().appearance.themeMode}));
        QVERIFY(runtime.settings().updateUiLanguage(
            {}, {.uiLanguage = original.get().general.uiLanguage}));
    });
    QVERIFY(runtime.settings().updateTheme(
        {}, {.themeId = ThemeIds::defaultThemeId(), .themeMode = ThemeIds::darkModeId()}));
    QVERIFY(runtime.settings().updateUiLanguage({}, {.uiLanguage = UiLanguageManager::English}));
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(runtime.project().renameTrack(
        commandContext(), Automation::TrackId(context->m_appModel->tracks().first()->id()),
        QStringLiteral("Unsaved during UI settings")));
    const auto version = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undo = historyManager->nextUndoEntry();
    const auto before = runtime.settings().getSettings();
    QVERIFY(before);
    const auto initialStyle = host.window->color();
    auto *menuBar = host.window->menuView();
    QVERIFY(menuBar);
    QAction *undoAction = nullptr;
    for (auto *entry : menuBar->actions()) {
        if (auto *menu = QuickMenu::fromAction(entry)) {
            for (auto *action : menu->actions()) {
                if (action->shortcut() == QKeySequence(QStringLiteral("Ctrl+Z")))
                    undoAction = action;
            }
        }
    }
    QVERIFY(undoAction && undoAction->isEnabled());
    const auto initialUndoText = undoAction->text();
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard files;
    Automation::AdmissionController admission;
    Automation::PublicAutomationRegistry registry(runtime, access, files, admission);
    const auto method = theme ? QStringLiteral("settings.theme.update")
                              : QStringLiteral("settings.ui_language.update");
    const auto field = theme ? QStringLiteral("theme_id") : QStringLiteral("ui_language");
    const auto target = theme ? ThemeIds::lightModeId() : UiLanguageManager::SimplifiedChinese;
    const auto targetThemeId = ThemeIds::defaultThemeId();
    const auto apply = [&] {
        return registry.invoke(method,
                               theme ? QJsonObject{{QStringLiteral("theme_id"), targetThemeId},
                                                   {QStringLiteral("theme_mode"), target}}
                                     : QJsonObject{{field, target}},
                               {.clientId = QStringLiteral("ui-settings-client"),
                                .source = Automation::InvocationSource::PublicJsonRpc});
    };
    const auto config = appOptions->configPath();
    TestSupport::FileWriteBlocker writeFailure(config);
    QVERIFY(writeFailure.block());
    QSignalSpy published(appOptions, &AppOptions::optionsChanged);
    QSignalSpy themeChanges(themes, &ThemeManager::themeChanged);
    QSignalSpy languageChanges(&languageManager, &UiLanguageManager::languageChanged);
    const auto failed = apply();
    QVERIFY(!failed);
    if (theme) {
        const auto scheme = QGuiApplication::styleHints()->colorScheme();
        QVERIFY(!runtime.settings().updateTheme({}, {.themeMode = ThemeIds::systemModeId()}));
        QCOMPARE(QGuiApplication::styleHints()->colorScheme(), scheme);
    }
    QVERIFY(published.isEmpty());
    QVERIFY(themeChanges.isEmpty());
    QVERIFY(languageChanges.isEmpty());
    QCOMPARE(failed.getError().fieldPath, field);
    const auto afterFailure = runtime.settings().getSettings();
    QVERIFY(afterFailure);
    QCOMPARE(afterFailure.get().general, before.get().general);
    QCOMPARE(afterFailure.get().appearance, before.get().appearance);
    QTRY_COMPARE(themes->currentThemeId(), ThemeIds::defaultThemeId());
    QTRY_COMPARE(themes->currentVariantId(), ThemeIds::darkModeId());
    QTRY_COMPARE(languageManager.effectiveLanguageId(), UiLanguageManager::English);
    QCOMPARE(host.window->color(), initialStyle);
    QCOMPARE(undoAction->text(), initialUndoText);
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QCOMPARE(historyManager->nextUndoEntry(), undo);

    QVERIFY(writeFailure.restore());
    const auto applied = apply();
    QVERIFY2(applied, qPrintable(applied ? QString{} : applied.getError().message));
    AppOptions stored;
    if (theme) {
        QCOMPARE(themeChanges.size(), 1);
        QCOMPARE(stored.appearance()->themeId, targetThemeId);
        QCOMPARE(stored.appearance()->themeMode, target);
        QTRY_COMPARE(themes->currentThemeId(), targetThemeId);
        QTRY_COMPARE(themes->currentVariantId(), target);
        QTRY_COMPARE(host.window->color(), themes->semanticColor(QStringLiteral("surface.window")));
        QVERIFY(host.window->color() != initialStyle);
    } else {
        QCOMPARE(stored.general()->uiLanguage, target);
        QTRY_COMPARE(languageManager.effectiveLanguageId(), target);
        QTRY_VERIFY(undoAction->text().startsWith(
            QCoreApplication::translate("MainMenuViewPrivate", "&Undo")));
        QVERIFY(undoAction->text() != initialUndoText);
        QCOMPARE(undoAction->shortcut(), QKeySequence(QStringLiteral("Ctrl+Z")));
    }
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QVERIFY(!historyManager->isOnSavePoint());
}

void ApplicationGuiTests::unavailableThemeAllowsModeChange() {
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    const auto restore = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateTheme(
            {}, {.themeId = original.get().appearance.themeId,
                 .themeMode = original.get().appearance.themeMode}));
    });

    appOptions->appearance()->themeId = QStringLiteral("missing-family");
    appOptions->appearance()->themeMode = ThemeIds::darkModeId();
    const auto changed = runtime.settings().updateTheme(
        {}, {.themeMode = ThemeIds::lightModeId()});
    QVERIFY2(changed, qPrintable(changed ? QString{} : changed.getError().message));
    QCOMPARE(appOptions->appearance()->themeId, QStringLiteral("missing-family"));
    QCOMPARE(appOptions->appearance()->themeMode, ThemeIds::lightModeId());

    AppOptions stored;
    QCOMPARE(stored.appearance()->themeId, QStringLiteral("missing-family"));
    QCOMPARE(stored.appearance()->themeMode, ThemeIds::lightModeId());
    auto *themes = ThemeManager::instance();
    QTRY_COMPARE(themes->currentThemeId(), ThemeIds::defaultThemeId());
    QTRY_COMPARE(themes->currentVariantId(), ThemeIds::lightModeId());
}
