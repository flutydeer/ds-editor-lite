#include "tst_application_gui.h"
#include "SettingsPageInputs.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/StartupArguments.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/GeneralPage.h"
#include "UI/Dialogs/Options/Pages/AppearancePage.h"
#include "UI/Dialogs/Options/Pages/DeveloperPage.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Window/MainWindow.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "Utils/UiLanguageManager.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/Support/JsonUtils.h>

#include <QAction>
#include <QGuiApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJSValue>
#include <QJsonObject>
#include <QKeySequence>
#include "UI/Utils/QuickMenu.h"
#include <QLocale>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTimer>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QUuid>
#include <QWheelEvent>
#include <QtTest/QTest>

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

using TestSupport::openOptionsPage;
using TestSupport::deferRestart;
using TestSupport::restartPrompt;

void ApplicationGuiTests::generalSettingsKeepSeparateDefaultLyricsForEachLanguage() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    const auto before = runtime.documentVersion();
    const auto chooseLanguage = [](AppOptionsDialog &panel, QQuickItem *choice, const QString &id) {
        TestSupport::chooseSetting(panel, choice, TestSupport::settingIndex(choice, id));
        QCOMPARE(choice->property("selectedValue").toString(), id);
    };
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::General);
        if (QTest::currentTestFailed())
            return;
        auto *language =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalSingingLanguage"));
        auto *lyric =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalDefaultLyric"));
        QVERIFY(language && lyric);
        chooseLanguage(panel, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        const auto retained = runtime.settings().getSettings();
        QVERIFY(retained);
        const auto retainedLyric = lyric->property("text").toString();
        const auto retainedModel = TestSupport::projectSnapshot(*context->m_appModel);
        const auto *retainedUndo = historyManager->nextUndoEntry();
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());
        TestSupport::enterSettingText(panel, lyric, QStringLiteral("rejected default"));
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().general, retained.get().general);
        QCOMPARE(lyric->property("text").toString(), retainedLyric);
        QCOMPARE(language->property("selectedValue").toString(), QStringLiteral("eng"));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), retainedModel);
        QCOMPARE(historyManager->nextUndoEntry(), retainedUndo);
        QVERIFY(writeFailure.restore());
        chooseLanguage(panel, language, QStringLiteral("cmn"));
        chooseLanguage(panel, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(lyric->property("text").toString(), retainedLyric);
        TestSupport::clickSetting(panel, lyric);
        QVERIFY(lyric->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        TestSupport::typeSettingText(panel, QStringLiteral("doo"));
        const auto *viewport =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsPageViewport"));
        QVERIFY(viewport);
        QTest::mouseClick(&panel, Qt::LeftButton, {}, viewport->mapToScene({8, 32}).toPoint());
        QTRY_VERIFY(!lyric->hasActiveFocus());
        QCOMPARE(appOptions->general()->defaultLyrics.value(QStringLiteral("eng")),
                 QStringLiteral("doo"));
        chooseLanguage(panel, language, QStringLiteral("cmn"));
        if (QTest::currentTestFailed())
            return;
        TestSupport::enterSettingText(panel, lyric, QStringLiteral("啦"));
        chooseLanguage(panel, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(lyric->property("text").toString(), QStringLiteral("doo"));
        QCOMPARE(appOptions->general()->defaultLyrics.value(QStringLiteral("cmn")),
                 QStringLiteral("啦"));
        QVERIFY(!lyric->hasActiveFocus());
        const auto lyricPosition = lyric->mapToScene({lyric->width() - 6, lyric->height() / 2});
        TestSupport::clickTextEditAction(
            *lyric, QCoreApplication::translate("QLineEdit", "Select All"), lyricPosition.toPoint());
        QTRY_VERIFY(lyric->hasActiveFocus());
        QCOMPARE(lyric->property("selectedText").toString(), QStringLiteral("doo"));
        panel.close();
    }
    AppOptions reopenedOptions;
    QCOMPARE(reopenedOptions.general()->defaultLyrics.value(QStringLiteral("eng")),
             QStringLiteral("doo"));
    QCOMPARE(reopenedOptions.general()->defaultLyrics.value(QStringLiteral("cmn")),
             QStringLiteral("啦"));
    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    auto *language =
        TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("generalSingingLanguage"));
    auto *lyric =
        TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("generalDefaultLyric"));
    QVERIFY(language && lyric);
    QCOMPARE(lyric->property("text").toString(), QStringLiteral("doo"));
    chooseLanguage(reopened, language, QStringLiteral("cmn"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(lyric->property("text").toString(), QStringLiteral("啦"));
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::switchingUiLanguagePreservesSettingsAndTheOpenDocument() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    auto general = settings.get().general;
    general.uiLanguage = UiLanguageManager::English;
    general.projectWindowMode = AppOptionsGlobal::ProjectWindowMode::Ask;
    general.defaultLyrics[general.defaultSingingLanguage] = QStringLiteral("retained lyric");
    QVERIFY(runtime.settings().updateGeneral({}, general));
    UiLanguageManager languageManager;
    languageManager.setPreference(general.uiLanguage);
    MainWindow window;
    window.resize(1200, 800);
    auto *menuBar = window.menuView();
    QVERIFY(menuBar);
    menuBar->setNativeMenuBar(false);
    window.show();
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QVERIFY(runtime.project().renameTrack(
        commandContext(), Automation::TrackId(context->m_appModel->tracks().first()->id()),
        QStringLiteral("Retained track name")));
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto selected = appStatus->selectedNotes.get();
    const auto *beforeUndo = historyManager->nextUndoEntry();
    QVERIFY(beforeUndo);
    QAction *undo = nullptr;
    for (auto *entry : menuBar->actions()) {
        if (auto *menu = QuickMenu::fromAction(entry)) {
            for (auto *action : menu->actions()) {
                if (action->shortcut() == QKeySequence(QStringLiteral("Ctrl+Z")))
                    undo = action;
            }
        }
    }
    QVERIFY(undo && undo->isEnabled());
    const auto englishUndo = undo->text();
    const auto englishQtCancel = QCoreApplication::translate("QPlatformTheme", "Cancel");

    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(&panel, Qt::Key_Down);
    QCOMPARE(panel.currentOption(), AppOptionsGlobal::Audio);
    auto *search = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsSearch"));
    QVERIFY(search);
    QTest::keySequence(&panel, QKeySequence::Find);
    QVERIFY(search->hasActiveFocus());
    TestSupport::typeSettingText(panel, QStringLiteral("MIDI"));
    QTest::keyClick(&panel, Qt::Key_Return);
    QCOMPARE(panel.currentOption(), AppOptionsGlobal::Midi);
    QVERIFY(!search->isVisible());
    QTest::keySequence(&panel, QKeySequence::Find);
    QVERIFY(search->hasActiveFocus());
    QTest::keyClick(&panel, Qt::Key_Escape);
    QVERIFY(!search->isVisible());
    QCOMPARE(panel.currentOption(), AppOptionsGlobal::Midi);
    openOptionsPage(panel, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    const auto textOf = [&panel](const QString &name) {
        auto *item = TestSupport::settingsItem(panel.bodyItem(), name);
        return item ? item->property("text").toString() : QString();
    };
    auto *projectWindow =
        TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("projectWindowMode"));
    QVERIFY(projectWindow);
    using AppOptionsGlobal::ProjectWindowMode;
    QCOMPARE(projectWindow->property("selectedValue").toInt(), int(ProjectWindowMode::Ask));
    TestSupport::chooseSetting(
        panel, projectWindow,
        TestSupport::settingIndex(projectWindow, int(ProjectWindowMode::CurrentWindow)));
    QCOMPARE(appOptions->general()->projectWindowMode, ProjectWindowMode::CurrentWindow);
    const auto selectedPage = panel.currentPage();
    for (const auto &preference :
         {UiLanguageManager::SimplifiedChinese, UiLanguageManager::English}) {
        auto *language =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalUiLanguage"));
        QVERIFY(language);
        TestSupport::chooseSetting(panel, language,
                                   TestSupport::settingIndex(language, preference));
        QTRY_VERIFY(languageManager.effectiveLanguageId() == preference &&
                    textOf(QStringLiteral("generalUiLanguageLabel")) ==
                        GeneralPage::tr("UI Language"));
        QCOMPARE(panel.currentPage(), selectedPage);
        QCOMPARE(textOf(QStringLiteral("optionsCategory%1").arg(selectedPage)),
                 AppOptionsDialog::tr("General"));
        QVERIFY(
            undo->text().startsWith(QCoreApplication::translate("MainMenuViewPrivate", "&Undo")));
        QCOMPARE(undo->shortcut(), QKeySequence(QStringLiteral("Ctrl+Z")));
        if (preference == UiLanguageManager::SimplifiedChinese)
            QVERIFY(undo->text() != englishUndo);
        else
            QCOMPARE(undo->text(), englishUndo);
        const auto qtCancel = QCoreApplication::translate("QPlatformTheme", "Cancel");
        QCOMPARE(qtCancel == englishQtCancel, preference == UiLanguageManager::English);
        auto *lyric =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalDefaultLyric"));
        QVERIFY(lyric);
        QCOMPARE(lyric->property("text").toString(), QStringLiteral("retained lyric"));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selected);
        QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
        AppOptions reopened;
        QCOMPARE(reopened.general()->uiLanguage, preference);
        QCOMPARE(reopened.general()->projectWindowMode, ProjectWindowMode::CurrentWindow);
        QCOMPARE(reopened.general()->defaultLyricForLanguage(general.defaultSingingLanguage),
                 QStringLiteral("retained lyric"));
    }
}

void ApplicationGuiTests::appearanceInputsPersistAcrossReopening() {
    MainWindow window;
    window.resize(1200, 800);
    window.show();
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto selectedNotes = appStatus->selectedNotes.get();
    const auto activeClip = appStatus->activeClipId.get();
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto savedAppearance = snapshot.get().appearance;
    const auto restore = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateAppearance({}, savedAppearance));
        QVERIFY(ThemeManager::instance()->applyThemePreference(savedAppearance.themeId));
    });
    QVERIFY(runtime.settings().updateTheme({}, {.themeId = ThemeIds::darkThemePreferenceId()}));
    const auto explicitThemeSettings = runtime.settings().getSettings();
    QVERIFY(explicitThemeSettings);
    const auto original = explicitThemeSettings.get().appearance;
    const bool enabled = !original.animationEnabled;
    const double scale = original.animationTimeScale == 1.75 ? 0.75 : 1.75;
    QString fontFamily;
    const auto controls = [](AppOptionsDialog &panel) {
        return qMakePair(
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceTheme")),
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceFont")));
    };
    {

        AppOptionsDialog panel({}, {.graphics = {}});
        openOptionsPage(panel, AppOptionsGlobal::Appearance);
        if (QTest::currentTestFailed())
            return;
        const auto [theme, font] = controls(panel);
        QVERIFY(theme);
        QVERIFY(font);
        const auto configPath = appOptions->configPath();
        TestSupport::FileWriteBlocker writeFailure(configPath);
        QVERIFY(writeFailure.block());
        const auto retainedTheme = ThemeManager::instance()->currentThemeId();
        const auto retainedStyle = window.color();
        const auto rejectedTheme =
            retainedTheme == ThemeIds::themeIdForPreference(ThemeIds::lightThemePreferenceId())
                ? ThemeIds::darkThemePreferenceId()
                : ThemeIds::lightThemePreferenceId();
        TestSupport::chooseSetting(panel, theme, TestSupport::settingIndex(theme, rejectedTheme));
        if (QTest::currentTestFailed())
            return;
        QPointer<MessageDialog> errorPrompt;
        QTRY_VERIFY((errorPrompt = TestSupport::visibleDialogForWindow<MessageDialog>(panel)));
        QVERIFY(!errorPrompt->title().isEmpty() && !errorPrompt->message().isEmpty());
        QCOMPARE(errorPrompt->color(), panel.color());
        QTest::keyClick(errorPrompt, Qt::Key_Escape);
        QTRY_VERIFY(!errorPrompt || !errorPrompt->isVisible());
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().appearance, original);
        QCOMPARE(theme->property("selectedValue").toString(), original.themeId);
        QCOMPARE(ThemeManager::instance()->currentThemeId(), retainedTheme);
        QCOMPARE(window.color(), retainedStyle);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
        QCOMPARE(appStatus->activeClipId.get(), activeClip);
        QVERIFY(writeFailure.restore());
        QColor darkWindowColor;
        for (const auto &preference :
             {ThemeIds::darkThemePreferenceId(), ThemeIds::lightThemePreferenceId()}) {
            TestSupport::chooseSetting(panel, theme, TestSupport::settingIndex(theme, preference));
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(ThemeManager::instance()->currentThemeId(),
                     ThemeIds::themeIdForPreference(preference));
            QCOMPARE(window.color(), ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
            QVERIFY(window.color().isValid());
            if (preference == ThemeIds::darkThemePreferenceId())
                darkWindowColor = window.color();
            else
                QVERIFY(window.color() != darkWindowColor);
        }
        int fontIndex = -1;
        for (int index = 1; index < font->property("count").toInt(); ++index) {
            if (!TestSupport::settingValueAt(font, index).toString().isEmpty() &&
                TestSupport::settingValueAt(font, index).toString() !=
                    QGuiApplication::font().family()) {
                fontIndex = index;
                break;
            }
        }
        QVERIFY(fontIndex > 0);
        fontFamily = TestSupport::settingValueAt(font, fontIndex).toString();
        const auto retainedFontSettings = runtime.settings().getSettings();
        QVERIFY(retainedFontSettings);
        const auto retainedFont = QGuiApplication::font();
        QVERIFY(writeFailure.block());
        TestSupport::chooseSetting(panel, font, fontIndex);
        const auto afterFontFailure = runtime.settings().getSettings();
        QVERIFY(afterFontFailure);
        QCOMPARE(afterFontFailure.get().appearance, retainedFontSettings.get().appearance);
        QCOMPARE(font->property("selectedValue").toString(),
                 retainedFontSettings.get().appearance.uiFontFamily);
        QCOMPARE(QGuiApplication::font(), retainedFont);
        QVERIFY(writeFailure.restore());
        TestSupport::chooseSetting(panel, font, fontIndex);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(QGuiApplication::font().family(), fontFamily);
        auto *backend = TestSupport::settingsItem(panel.bodyItem(),
                                                  QStringLiteral("appearanceGraphicsBackend"));
        QVERIFY(backend);
        QVERIFY(backend->isEnabled());
        TestSupport::chooseSetting(
            panel, backend, TestSupport::settingIndex(backend, QStringLiteral("software")));
        deferRestart(panel);
        if (QTest::currentTestFailed())
            return;
        auto *animation = TestSupport::settingsItem(panel.bodyItem(),
                                                    QStringLiteral("appearanceAnimationEnabled"));
        auto *duration = TestSupport::settingsItem(panel.bodyItem(),
                                                   QStringLiteral("appearanceAnimationTimeScale"));
        QVERIFY(animation);
        QVERIFY(duration);
        QVERIFY(animation->isVisible() && duration->isVisible());
        QCOMPARE(animation->property("checked").toBool(), original.animationEnabled);

        const auto retainedAppearance = runtime.settings().getSettings();
        QVERIFY(retainedAppearance);
        const auto retainedStyleForOptions = window.color();
        QVERIFY(writeFailure.block());
        auto *nativeFrame =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceNativeFrame"));
        QVERIFY(nativeFrame);
        TestSupport::clickSetting(panel, nativeFrame);
        QCOMPARE(nativeFrame->property("checked").toBool(),
                 retainedAppearance.get().appearance.useNativeFrame);
        QVERIFY(!restartPrompt(panel));
        TestSupport::clickSetting(panel, animation);
        const auto afterOptionsFailure = runtime.settings().getSettings();
        QVERIFY(afterOptionsFailure);
        QCOMPARE(afterOptionsFailure.get().appearance, retainedAppearance.get().appearance);
        QCOMPARE(animation->property("checked").toBool(),
                 retainedAppearance.get().appearance.animationEnabled);
        QCOMPARE(window.color(), retainedStyleForOptions);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
        QCOMPARE(appStatus->activeClipId.get(), activeClip);
        QVERIFY(writeFailure.restore());
        TestSupport::clickSetting(panel, animation);
        QCOMPARE(animation->property("checked").toBool(), enabled);
        TestSupport::clickSetting(panel, duration);
        QVERIFY(duration->hasActiveFocus());
        QGuiApplication::clipboard()->setText(QLocale().toString(scale));
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        QTest::keySequence(&panel, QKeySequence::Paste);
        QCOMPARE(QLocale().toDouble(duration->property("text").toString()), scale);
        QVERIFY(duration->property("acceptableInput").toBool());
        auto *hints = QGuiApplication::styleHints();
        const auto tabBehavior = hints->tabFocusBehavior();
        const auto restoreTabBehavior = qScopeGuard([&] { hints->setTabFocusBehavior(tabBehavior); });
        hints->setTabFocusBehavior(Qt::TabFocusTextControls);
        QSignalSpy committed(duration, SIGNAL(editingFinished()));
        QTest::keyClick(&panel, Qt::Key_Tab);
        QCOMPARE(committed.size(), 1);
        QVERIFY(!duration->hasActiveFocus());
        QTest::keyClick(&panel, Qt::Key_Backtab);
        QVERIFY(duration->hasActiveFocus());

        const auto changed = runtime.settings().getSettings();
        QVERIFY(changed);
        QCOMPARE(changed.get().appearance.animationEnabled, enabled);
        QCOMPARE(changed.get().appearance.animationTimeScale, scale);
        QCOMPARE(changed.get().appearance.themeId, ThemeIds::lightThemePreferenceId());
        QCOMPARE(changed.get().appearance.uiFontFamily, fontFamily);
        QFile config(appOptions->configPath());
        QVERIFY(config.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const auto saved = QJsonDocument::fromJson(config.readAll(), &error);
        QCOMPARE(error.error, QJsonParseError::NoError);
        const auto appearance = saved.object().value(QStringLiteral("appearance")).toObject();
        QCOMPARE(appearance.value(QStringLiteral("animationEnabled")).toBool(), enabled);
        QCOMPARE(appearance.value(QStringLiteral("animationTimeScale")).toDouble(), scale);
        QCOMPARE(appearance.value(QStringLiteral("themeId")).toString(),
                 ThemeIds::lightThemePreferenceId());
        QCOMPARE(appearance.value(QStringLiteral("uiFontFamily")).toString(), fontFamily);
        QCOMPARE(appearance.value(QStringLiteral("graphicsBackend")).toString(),
                 QStringLiteral("software"));

        // The seconds-axis lane switch owns the same option the track-editor lane
        // menu writes, so toggling it here must persist immediately.
        auto *timeLane =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceShowTimeLane"));
        QVERIFY(timeLane);
        const auto timeLaneBefore = runtime.settings().getSettings().get().appearance.showTimeLane;
        QCOMPARE(timeLane->property("checked").toBool(), timeLaneBefore);
        TestSupport::clickSetting(panel, timeLane);
        QCOMPARE(runtime.settings().getSettings().get().appearance.showTimeLane, !timeLaneBefore);
        TestSupport::clickSetting(panel, timeLane);
        QCOMPARE(runtime.settings().getSettings().get().appearance.showTimeLane, timeLaneBefore);
        panel.close();
    }

    using Overrides = AppEnvironment::GraphicsBackendOverrides;
    const auto args = StartupArguments::parseArguments({QStringLiteral("--graphics-backend=auto")});
    QVERIFY(args.isValid());
    const auto forced = Overrides::fromEnvironment(args.graphicsBackend, {});
    AppOptionsDialog reopened({}, {.graphics = forced});
    openOptionsPage(reopened, AppOptionsGlobal::Appearance);
    if (QTest::currentTestFailed())
        return;
    const auto [theme, font] = controls(reopened);
    QVERIFY(theme);
    QVERIFY(font);
    QCOMPARE(theme->property("selectedValue").toString(), ThemeIds::lightThemePreferenceId());
    QCOMPARE(font->property("selectedValue").toString(), fontFamily);
    auto *backend =
        TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("appearanceGraphicsBackend"));
    QVERIFY(backend);
    QVERIFY(!backend->isEnabled());
    QCOMPARE(backend->property("selectedValue").toString(), QStringLiteral("auto"));
    const std::pair<const char *, const char *> overrides[] = {
        {"QT_QUICK_BACKEND", "software"},
        {"QMLSCENE_DEVICE", "software"},
        {"QSG_RHI_BACKEND", "opengl"},
    };
    for (const auto &[name, value] : overrides) {
        QProcessEnvironment env;
        env.insert(QString::fromLatin1(name), QString::fromLatin1(value));
        AppearancePage page(&reopened, Overrides::fromEnvironment(std::nullopt, env));
        QVERIFY2(!page.values().get(Setting::Key::GraphicsBackendEditable).toBool(), name);
        QVERIFY(!page.commit(Setting::Key::GraphicsBackend, QStringLiteral("auto")));
    }
    AppOptions saved;
    QCOMPARE(saved.appearance()->graphicsBackend, AppOptionsGlobal::GraphicsBackend::Software);
    auto *animation = TestSupport::settingsItem(reopened.bodyItem(),
                                                QStringLiteral("appearanceAnimationEnabled"));
    auto *duration = TestSupport::settingsItem(reopened.bodyItem(),
                                               QStringLiteral("appearanceAnimationTimeScale"));
    QVERIFY(animation);
    QVERIFY(duration);
    QCOMPARE(animation->property("checked").toBool(), enabled);
    QCOMPARE(QLocale().toDouble(duration->property("text").toString()), scale);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
    QCOMPARE(appStatus->activeClipId.get(), activeClip);
    QVERIFY(!historyManager->canUndo());
}
