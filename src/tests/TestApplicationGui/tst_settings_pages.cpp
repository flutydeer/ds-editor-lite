#include "tst_application_gui.h"
#include "SettingsPageInputs.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/EditorAutomationRuntimeStatus.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/StartupArguments.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/GeneralPage.h"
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
#include <lite/GUI/Theme/ThemeLoader.h>
#include <lite/Support/JsonUtils.h>

#include <QAction>
#include <QGuiApplication>
#include <QClipboard>
#include <QColor>
#include <tuple>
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

void ApplicationGuiTests::themePreviewsFallBackWithinBrokenFamily() {
    QTemporaryDir themeRoot;
    QVERIFY(themeRoot.isValid());

    const auto writeResource = [](const QString &source, const QString &target) {
        QFile input(source);
        if (!input.open(QIODevice::ReadOnly))
            return false;
        QFile output(target);
        if (!output.open(QIODevice::WriteOnly))
            return false;
        const auto content = input.readAll();
        return output.write(content) == content.size();
    };
    const auto writeBytes = [](const QString &target, const QByteArray &content) {
        QFile output(target);
        if (!output.open(QIODevice::WriteOnly))
            return false;
        return output.write(content) == content.size();
    };

    const QString familyId = QStringLiteral("broken-family");
    const QDir familyRoot(QDir(themeRoot.path()).filePath(familyId));
    QVERIFY(QDir().mkpath(familyRoot.filePath(QStringLiteral("dark"))));
    QVERIFY(QDir().mkpath(familyRoot.filePath(QStringLiteral("light"))));
    QVERIFY(writeBytes(familyRoot.filePath(QStringLiteral("theme.json")),
                       R"({"name":"Broken Family","variants":["dark","light"]})"));
    QVERIFY(writeResource(QStringLiteral(":/theme/lite/base.qss"),
                          familyRoot.filePath(QStringLiteral("base.qss"))));
    QVERIFY(writeResource(QStringLiteral(":/theme/lite/lyricwrapview.qss"),
                          familyRoot.filePath(QStringLiteral("lyric.qss"))));
    QVERIFY(writeResource(QStringLiteral(":/theme/lite/dark/app-color-palette.json"),
                          familyRoot.filePath(QStringLiteral("app-color-palette.json"))));
    for (const auto &variantId : {QStringLiteral("dark"), QStringLiteral("light")}) {
        const QJsonObject manifestObject{
            {QStringLiteral("name"), QStringLiteral("Broken Family %1").arg(variantId)},
            {QStringLiteral("colorType"), variantId},
            {QStringLiteral("colors"), QStringLiteral("colors.json")},
            {QStringLiteral("styleSheets"), QJsonArray{QStringLiteral("base.qss")}},
            {QStringLiteral("appColorPalette"), QStringLiteral("app-color-palette.json")},
            {QStringLiteral("lyricStyleSheet"), QStringLiteral("lyric.qss")},
        };
        const auto manifest = QJsonDocument(manifestObject).toJson(QJsonDocument::Compact);
        QVERIFY(writeBytes(familyRoot.filePath(variantId + QStringLiteral("/manifest.json")),
                           manifest));
    }
    QVERIFY(writeResource(QStringLiteral(":/theme/lite/dark/colors.json"),
                          familyRoot.filePath(QStringLiteral("dark/colors.json"))));
    QVERIFY(writeBytes(familyRoot.filePath(QStringLiteral("light/colors.json")), "{"));

    const bool hadThemeRoot = qEnvironmentVariableIsSet("DS_EDITOR_THEME_DIR");
    const auto previousThemeRoot = qgetenv("DS_EDITOR_THEME_DIR");
    auto *manager = ThemeManager::instance();
    const auto previousTheme = manager->currentThemeId();
    const auto previousVariant = manager->currentVariantId();
    const auto restore = qScopeGuard([&] {
        if (hadThemeRoot)
            qputenv("DS_EDITOR_THEME_DIR", previousThemeRoot);
        else
            qunsetenv("DS_EDITOR_THEME_DIR");
        if (!previousTheme.isEmpty() && !previousVariant.isEmpty())
            manager->applyTheme(previousTheme, previousVariant);
    });

    qputenv("DS_EDITOR_THEME_DIR", themeRoot.path().toUtf8());
    QVERIFY2(manager->applyThemeSelection(ThemeIds::defaultThemeId(), ThemeIds::lightModeId()),
             qPrintable(ThemeLoader::lastError()));
    const auto fallback = ThemeLoader::load(familyId, QStringLiteral("dark"));
    QVERIFY2(fallback.has_value(), qPrintable(ThemeLoader::lastError()));

    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    auto *theme =
        TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceTheme"));
    QVERIFY(theme);
    bool found = false;
    for (const auto &value : theme->property("previews").toList()) {
        const auto preview = value.toMap();
        if (preview.value(QStringLiteral("id")).toString() != familyId)
            continue;
        found = true;
        QCOMPARE(preview.value(QStringLiteral("window")).value<QColor>(),
                 fallback->semanticColors.value(QStringLiteral("surface.window")));
    }
    QVERIFY(found);
    panel.close();
}

void ApplicationGuiTests::pageTurnSettingsPersistFromEditorPage() {
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto savedAppearance = snapshot.get().appearance;
    const auto restore = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateAppearance({}, savedAppearance));
    });

    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Editor);
        if (QTest::currentTestFailed())
            return;
        auto *animation = TestSupport::settingsItem(
            panel.bodyItem(), QStringLiteral("appearancePageTurnAnimation"));
        auto *ratio = TestSupport::settingsItem(
            panel.bodyItem(), QStringLiteral("appearancePageTurnRatio"));
        QVERIFY(animation && ratio);
        QCOMPARE(animation->property("selectedValue").toInt(),
                 int(AppOptionsGlobal::AutoPageTurnAnimation::Instant));
        QCOMPARE(ratio->property("selectedValue").toInt(), 90);

        TestSupport::chooseSetting(
            panel, animation,
            TestSupport::settingIndex(
                animation, int(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll)));
        QTRY_COMPARE(appOptions->appearance()->autoPageTurnAnimation,
                     AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll);
        TestSupport::chooseSetting(panel, ratio, TestSupport::settingIndex(ratio, 80));
        QTRY_COMPARE(appOptions->appearance()->autoPageTurnRatioPercent, 80);

        const auto stored = runtime.settings().getSettings();
        QVERIFY(stored);
        QCOMPARE(stored.get().appearance.autoPageTurnAnimation,
                 AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll);
        QCOMPARE(stored.get().appearance.autoPageTurnRatioPercent, 80);
        panel.close();
    }

    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Editor);
    if (QTest::currentTestFailed())
        return;
    auto *animation = TestSupport::settingsItem(
        reopened.bodyItem(), QStringLiteral("appearancePageTurnAnimation"));
    auto *ratio = TestSupport::settingsItem(
        reopened.bodyItem(), QStringLiteral("appearancePageTurnRatio"));
    QVERIFY(animation && ratio);
    QCOMPARE(animation->property("selectedValue").toInt(),
             int(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll));
    QCOMPARE(ratio->property("selectedValue").toInt(), 80);
    reopened.close();
}

void ApplicationGuiTests::notePreviewSettingPersistsFromEditorPage() {
    auto &settings = context->m_coreRuntime->settings();
    const auto original = settings.getSettings();
    QVERIFY(original);
    const auto restore =
        qScopeGuard([&] { QVERIFY(settings.updateGeneral({}, original.get().general)); });

    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Editor);
    if (QTest::currentTestFailed())
        return;
    auto *toggle =
        TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalNotePreview"));
    QVERIFY(toggle);
    QVERIFY(toggle->property("checked").toBool());
    TestSupport::clickSetting(panel, toggle);
    QVERIFY(!toggle->property("checked").toBool());
    const auto changed = settings.getSettings();
    QVERIFY(changed);
    QVERIFY(!changed.get().general.previewNotesWhileEditing);

    QJsonObject saved;
    TestSupport::readSavedOptions(saved);
    GeneralOption reloaded;
    reloaded.load(saved.value(reloaded.key()).toObject());
    QVERIFY(!reloaded.previewNotesWhileEditing);
    panel.close();
}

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
        openOptionsPage(panel, AppOptionsGlobal::Editor);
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
    openOptionsPage(reopened, AppOptionsGlobal::Editor);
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
    QCOMPARE(panel.currentOption(), AppOptionsGlobal::Editor);
    auto *search = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsSearch"));
    QVERIFY(search);
    QTest::keySequence(&panel, QKeySequence::Find);
    QVERIFY(search->hasActiveFocus());
    TestSupport::typeSettingText(panel, QStringLiteral("MIDI"));
    QQuickItem *midiResult = nullptr;
    QTRY_VERIFY((midiResult = TestSupport::settingsItem(
                     panel.bodyItem(), QStringLiteral("optionsSearchResult_midiDevice"))));
    TestSupport::polishQuickLayout(*midiResult);
    const auto midiBounds = TestSupport::visibleSettingBounds(*midiResult);
    QVERIFY(!midiBounds.isEmpty());
    QTest::mouseClick(&panel, Qt::LeftButton, {}, midiBounds.center().toPoint());
    QTRY_COMPARE(panel.currentOption(), AppOptionsGlobal::Midi);
    QTRY_VERIFY(search->property("text").toString().isEmpty());
    QVERIFY(search->isVisible());
    QTest::keySequence(&panel, QKeySequence::Find);
    QVERIFY(search->hasActiveFocus());
    QTest::keyClick(&panel, Qt::Key_Escape);
    QVERIFY(search->isVisible());
    QVERIFY(search->property("text").toString().isEmpty());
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
        QCOMPARE(appOptions->general()->defaultLyricForLanguage(general.defaultSingingLanguage),
                 QStringLiteral("retained lyric"));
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

void ApplicationGuiTests::optionsSearchGroupsResultsAndRevealsTheRow() {
    using namespace Automation::AutomationRuntimeStatus;
    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    auto *body = panel.bodyItem();
    auto *search = TestSupport::settingsItem(body, QStringLiteral("optionsSearch"));
    auto *searchView = TestSupport::settingsItem(body, QStringLiteral("optionsSearchView"));
    QVERIFY(search && searchView);
    QVERIFY(search->isVisible());
    QVERIFY(!searchView->isVisible());
    QCOMPARE(search->property("placeholderText").toString(),
             QCoreApplication::translate("AppOptionsDialog", "Find settings"));
    QVERIFY(!search->property("placeholderText").toString().contains(QStringLiteral("Ctrl+F")));
    QTest::keySequence(&panel, QKeySequence::Find);
    QVERIFY(search->hasActiveFocus());
    const auto restartText = QCoreApplication::translate("SettingsRow", "Takes effect after restart");
    for (const auto &name :
         {QStringLiteral("appearanceNativeFrame"), QStringLiteral("appearanceGraphicsBackend")}) {
        auto *row = TestSupport::settingsItem(body, QStringLiteral("optionsRow_") + name);
        QVERIFY(row);
        auto *tag = TestSupport::settingsItem(row, QStringLiteral("optionsRestartTag"));
        QVERIFY(tag && tag->isVisible());
        QCOMPARE(tag->property("text").toString(), restartText);
    }
    auto *languageRow = TestSupport::settingsItem(body, QStringLiteral("optionsRow_generalUiLanguage"));
    QVERIFY(languageRow);
    auto *languageTag = TestSupport::settingsItem(languageRow, QStringLiteral("optionsRestartTag"));
    QVERIFY(languageTag && !languageTag->isVisible());

    const auto typeQuery = [&](const QString &query) {
        QTest::keySequence(&panel, QKeySequence::Find);
        QTRY_VERIFY(search->hasActiveFocus());
        TestSupport::typeSettingText(panel, query);
        QTRY_COMPARE(search->property("text").toString(), query);
    };
    const auto resultEntries = [&]() {
        QList<QQuickItem *> entries;
        const auto visit = [&](const auto &visit, QQuickItem *item) -> void {
            if (!item)
                return;
            if (item->objectName().startsWith(QStringLiteral("optionsSearchResult_")))
                entries.append(item);
            for (auto *child : item->childItems())
                visit(visit, child);
        };
        visit(visit, body);
        return entries;
    };

    typeQuery(QStringLiteral("LibreSVIP"));
    QTRY_VERIFY(searchView->isVisible());
    QVERIFY(!TestSupport::settingsItem(body, QStringLiteral("optionsContent0"))->isVisible());
    auto *libre =
        TestSupport::settingsItem(body, QStringLiteral("optionsSearchResult_generalLibreSvipPath"));
    QVERIFY(libre);
    QTRY_COMPARE(resultEntries().size(), 1);
    auto *title = TestSupport::settingsItem(libre, QStringLiteral("optionsSearchResultTitle"));
    auto *help = TestSupport::settingsItem(libre, QStringLiteral("optionsSearchResultHelp"));
    auto *path = TestSupport::settingsItem(libre, QStringLiteral("optionsSearchResultPath"));
    QVERIFY(title && help && path);
    const auto accent =
        ThemeManager::instance()->semanticColor(QStringLiteral("text.accent")).name();
    const auto titleMarkup = title->property("text").toString();
    QVERIFY2(titleMarkup.contains(
                 QStringLiteral("<font color=\"%1\">LibreSVIP</font>").arg(accent)),
             qPrintable(titleMarkup));
    QVERIFY(!titleMarkup.contains(QStringLiteral("<mark")));
    QCOMPARE(help->property("text").toString(), QString());
    QVERIFY(!help->isVisible());
    QCOMPARE(path->property("text").toString(),
             AppOptionsDialog::tr("Files and Data") + QStringLiteral(" › ")
                 + QCoreApplication::translate("OptionsCatalog", "External Tools"));
    auto *fileGroupTitle =
        TestSupport::settingsItem(body, QStringLiteral("optionsSearchGroupTitle5"));
    QVERIFY(fileGroupTitle);
    QCOMPARE(fileGroupTitle->property("text").toString(), AppOptionsDialog::tr("Files and Data"));
    TestSupport::polishQuickLayout(*body);
    QCOMPARE(title->mapToScene(QPointF{}).x(), fileGroupTitle->mapToScene(QPointF{}).x());

    typeQuery(QStringLiteral("model"));
    QTRY_VERIFY(TestSupport::settingsItem(
        body, QStringLiteral("optionsSearchResult_generalGameDirectory")));
    QTRY_VERIFY(TestSupport::settingsItem(
        body, QStringLiteral("optionsSearchResult_generalPitchModelPath")));
    QVERIFY(!TestSupport::settingsItem(
        body, QStringLiteral("optionsSearchResult_generalLibreSvipPath")));

    typeQuery(QStringLiteral("convert"));
    QTRY_VERIFY(TestSupport::settingsItem(
        body, QStringLiteral("optionsSearchResult_generalLibreSvipPath")));

    typeQuery(QCoreApplication::translate(
        "InferencePage", "Smooth the pitch curve with a sinusoidal kernel"));
    QTRY_VERIFY(TestSupport::settingsItem(
        body, QStringLiteral("optionsSearchResult_inferencePitchSmooth")));

    typeQuery(QCoreApplication::translate("OptionsCatalog", "Generation Quality"));
    for (const auto &name :
         {QStringLiteral("inferenceSamplingSteps"), QStringLiteral("inferenceDepth"),
          QStringLiteral("inferencePitchSmooth")}) {
        QTRY_VERIFY(TestSupport::settingsItem(
            body, QStringLiteral("optionsSearchResult_") + name));
    }

    typeQuery(AppOptionsDialog::tr("Developer Options"));
    QTRY_VERIFY(TestSupport::settingsItem(body, QStringLiteral("optionsSearchEmpty"))->isVisible());
    QTRY_COMPARE(resultEntries().size(), 0);

    typeQuery(QStringLiteral("device"));
    auto *audioGroup =
        TestSupport::settingsItem(body, QStringLiteral("optionsSearchGroupTitle2"));
    auto *midiGroup = TestSupport::settingsItem(body, QStringLiteral("optionsSearchGroupTitle3"));
    auto *inferenceGroup =
        TestSupport::settingsItem(body, QStringLiteral("optionsSearchGroupTitle4"));
    QTRY_VERIFY(audioGroup && midiGroup && inferenceGroup);
    QTRY_VERIFY(audioGroup->isVisible() && midiGroup->isVisible() && inferenceGroup->isVisible());
    TestSupport::polishQuickLayout(*body);
    QTRY_VERIFY(audioGroup->mapToScene(QPointF{}).y() < midiGroup->mapToScene(QPointF{}).y());
    QTRY_VERIFY(midiGroup->mapToScene(QPointF{}).y() < inferenceGroup->mapToScene(QPointF{}).y());

    typeQuery(restartText);
    for (const auto &name :
         {QStringLiteral("appearanceNativeFrame"), QStringLiteral("appearanceGraphicsBackend"),
          QStringLiteral("inferenceExecutionProvider"), QStringLiteral("inferenceRunVocoderOnCpu"),
          QStringLiteral("generalPackagePaths")}) {
        QTRY_VERIFY(TestSupport::settingsItem(body, QStringLiteral("optionsSearchResult_") + name));
    }
    QVERIFY(!TestSupport::settingsItem(body, QStringLiteral("optionsSearchResult_appearanceTheme")));

    typeQuery(QStringLiteral("MIDI"));
    auto *first = TestSupport::settingsItem(body, QStringLiteral("optionsSearchResult_midiDevice"));
    auto *second =
        TestSupport::settingsItem(body, QStringLiteral("optionsSearchResult_midiSynthesizer"));
    QVERIFY(first && second);
    auto *firstBackground =
        TestSupport::settingsItem(first, QStringLiteral("optionsSearchResultBackground"));
    QVERIFY(firstBackground);
    QCOMPARE(firstBackground->property("color").value<QColor>().alpha(), 0);
    const auto pageBeforeKeys = panel.currentOption();
    QTest::keyClick(&panel, Qt::Key_Down);
    QTest::keyClick(&panel, Qt::Key_Return);
    QTRY_COMPARE(panel.currentOption(), pageBeforeKeys);
    QCOMPARE(search->property("text").toString(), QStringLiteral("MIDI"));
    QTRY_VERIFY(searchView->isVisible());

    typeQuery(QStringLiteral("convert"));
    auto *libreEntry =
        TestSupport::settingsItem(body, QStringLiteral("optionsSearchResult_generalLibreSvipPath"));
    QVERIFY(libreEntry);
    QTRY_VERIFY(libreEntry->isVisible());
    const auto librePoint = libreEntry->mapToScene(libreEntry->boundingRect().center()).toPoint();
    QVERIFY(QRect(QPoint{}, panel.size()).contains(librePoint));
    QTest::mouseClick(&panel, Qt::LeftButton, {}, librePoint);
    QTRY_COMPARE(panel.currentOption(), AppOptionsGlobal::FileData);
    QTRY_VERIFY(search->property("text").toString().isEmpty());
    auto *fileRow = TestSupport::settingsItem(body, QStringLiteral("optionsRow_generalLibreSvipPath"));
    QVERIFY(fileRow);
    QTRY_VERIFY(fileRow->property("highlighted").toBool());
    auto *fileContent = TestSupport::currentSettingsContent(panel);
    auto *fileViewport =
        TestSupport::settingsItem(fileContent, QStringLiteral("optionsPageViewport"));
    QVERIFY(fileViewport);
    QTRY_VERIFY(fileViewport->mapRectToScene(fileViewport->boundingRect())
                    .contains(fileRow->mapRectToScene(fileRow->boundingRect()).center()));
    auto *packageRow =
        TestSupport::settingsItem(body, QStringLiteral("optionsRow_generalPackagePaths"));
    QVERIFY(packageRow);
    auto *packageTag = TestSupport::settingsItem(packageRow, QStringLiteral("optionsRestartTag"));
    QVERIFY(packageTag && packageTag->isVisible());
    QCOMPARE(packageTag->property("text").toString(), restartText);

    const auto previousError = qApp->property(ErrorProperty);
    const auto restoreError = qScopeGuard([&] { qApp->setProperty(ErrorProperty, previousError); });
    qApp->setProperty(ErrorProperty, QString());
    typeQuery(QCoreApplication::translate("AutomationPage", "Last Error"));
    QTRY_VERIFY(TestSupport::settingsItem(body, QStringLiteral("optionsSearchEmpty"))->isVisible());
    QTRY_VERIFY(!TestSupport::settingsItem(
        body, QStringLiteral("optionsSearchResult_automationLastError")));
    qApp->setProperty(ErrorProperty, QStringLiteral("cannot bind"));
    QTRY_VERIFY(TestSupport::settingsItem(
        body, QStringLiteral("optionsSearchResult_automationLastError")));
    qApp->setProperty(ErrorProperty, QString());
    QTRY_VERIFY(!TestSupport::settingsItem(
        body, QStringLiteral("optionsSearchResult_automationLastError")));

    typeQuery(QStringLiteral("zzzz-no-setting"));
    QTRY_VERIFY(TestSupport::settingsItem(body, QStringLiteral("optionsSearchEmpty"))->isVisible());
    QCOMPARE(TestSupport::settingsItem(body, QStringLiteral("optionsSearchEmptyTitle"))
                 ->property("text").toString(),
             QCoreApplication::translate("OptionsCatalog", "No settings match “%1”.")
                 .arg(QStringLiteral("zzzz-no-setting")));
    QCOMPARE(TestSupport::settingsItem(body, QStringLiteral("optionsSearchEmptyHint"))
                 ->property("text").toString(),
             QCoreApplication::translate("OptionsCatalog", "Try a shorter keyword."));
    QTRY_COMPARE(resultEntries().size(), 0);
    auto *current = TestSupport::currentSettingsContent(panel);
    QVERIFY(current);
    QVERIFY(!current->isVisible());
    QTest::keyClick(&panel, Qt::Key_Escape);
    QTRY_VERIFY(search->property("text").toString().isEmpty());
    QTRY_VERIFY(!searchView->isVisible());
    QTRY_VERIFY(current->isVisible());
    QVERIFY(search->isVisible());
    QVERIFY(panel.isVisible());
    QCOMPARE(panel.currentOption(), AppOptionsGlobal::FileData);
    panel.close();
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
        QVERIFY(ThemeManager::instance()->applyThemeSelection(savedAppearance.themeId,
                                                              savedAppearance.themeMode));
    });
    QVERIFY(runtime.settings().updateTheme(
        {}, {.themeId = ThemeIds::defaultThemeId(), .themeMode = ThemeIds::darkModeId()}));
    const auto explicitThemeSettings = runtime.settings().getSettings();
    QVERIFY(explicitThemeSettings);
    const auto original = explicitThemeSettings.get().appearance;
    const bool enabled = !original.animationEnabled;
    const double scale = original.animationTimeScale == 1.75 ? 0.75 : 1.75;
    QString fontFamily;
    const auto controls = [](AppOptionsDialog &panel) {
        return std::make_tuple(
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceTheme")),
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceThemeMode")),
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceFont")));
    };
    {

        AppOptionsDialog panel({}, {.graphics = {}});
        openOptionsPage(panel, AppOptionsGlobal::General);
        if (QTest::currentTestFailed())
            return;
        const auto [theme, themeMode, font] = controls(panel);
        QVERIFY(theme);
        QVERIFY(themeMode);
        QVERIFY(font);
        auto *neutralPreview =
            TestSupport::settingsItem(panel.bodyItem(),
                                      QStringLiteral("appearanceThemePreview_neutral"));
        QVERIFY(neutralPreview);
        const auto darkNeutralWindow =
            neutralPreview->property("colors").toMap().value(QStringLiteral("window")).value<QColor>();
        QVERIFY(darkNeutralWindow.isValid());
        auto *neutralOption = TestSupport::settingsItem(
            panel.bodyItem(), QStringLiteral("appearanceThemeOption_neutral"));
        QVERIFY(neutralOption);
        QCOMPARE(neutralPreview->mapRectToItem(neutralOption, neutralPreview->boundingRect()),
                 QRectF(4, 4, 160, 100));
        const auto configPath = appOptions->configPath();
        TestSupport::FileWriteBlocker writeFailure(configPath);
        QVERIFY(writeFailure.block());
        const auto retainedTheme = ThemeManager::instance()->currentThemeId();
        const auto retainedVariant = ThemeManager::instance()->currentVariantId();
        const auto retainedStyle = window.color();
        const auto rejectedTheme =
            original.themeMode == ThemeIds::lightModeId() ? ThemeIds::darkModeId()
                                                          : ThemeIds::lightModeId();
        TestSupport::chooseSetting(panel, themeMode,
                                   TestSupport::settingIndex(themeMode, rejectedTheme));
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
        QCOMPARE(themeMode->property("selectedValue").toString(), original.themeMode);
        QCOMPARE(ThemeManager::instance()->currentThemeId(), retainedTheme);
        QCOMPARE(ThemeManager::instance()->currentVariantId(), retainedVariant);
        QCOMPARE(window.color(), retainedStyle);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
        QCOMPARE(appStatus->activeClipId.get(), activeClip);
        QVERIFY(writeFailure.restore());
        QColor darkWindowColor;
        QColor lightWindowColor;
        for (const auto &mode : {ThemeIds::darkModeId(), ThemeIds::lightModeId()}) {
            TestSupport::chooseSetting(panel, themeMode, TestSupport::settingIndex(themeMode, mode));
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(ThemeManager::instance()->currentThemeId(), ThemeIds::defaultThemeId());
            QCOMPARE(ThemeManager::instance()->currentVariantId(), mode);
            QCOMPARE(window.color(), ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
            QVERIFY(window.color().isValid());
            if (mode == ThemeIds::darkModeId())
                darkWindowColor = window.color();
            else {
                lightWindowColor = window.color();
                QVERIFY(lightWindowColor != darkWindowColor);
            }
        }
        neutralPreview =
            TestSupport::settingsItem(panel.bodyItem(),
                                      QStringLiteral("appearanceThemePreview_neutral"));
        QVERIFY(neutralPreview);
        const auto lightNeutralWindow =
            neutralPreview->property("colors").toMap().value(QStringLiteral("window")).value<QColor>();
        QVERIFY(lightNeutralWindow.isValid());
        QVERIFY(lightNeutralWindow != darkNeutralWindow);
        auto *neutralName = TestSupport::settingsItem(
            panel.bodyItem(), QStringLiteral("appearanceThemeName_neutral"));
        QVERIFY(neutralName);
        TestSupport::clickSetting(panel, neutralName);
        QCOMPARE(ThemeManager::instance()->currentThemeId(), ThemeIds::defaultThemeId());
        QCOMPARE(theme->property("selectedValue").toString(), ThemeIds::defaultThemeId());
        neutralOption = TestSupport::settingsItem(
            panel.bodyItem(), QStringLiteral("appearanceThemeOption_neutral"));
        QVERIFY(neutralOption);
        TestSupport::clickSetting(panel, neutralOption);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(ThemeManager::instance()->currentThemeId(), QStringLiteral("neutral"));
        QCOMPARE(ThemeManager::instance()->currentVariantId(), ThemeIds::lightModeId());
        QVERIFY(window.color() != lightWindowColor);
        QTRY_COMPARE(theme->property("selectedValue").toString(), QStringLiteral("neutral"));
        auto *selectedNeutral = TestSupport::settingsItem(
            panel.bodyItem(), QStringLiteral("appearanceThemeOption_neutral"));
        QVERIFY(selectedNeutral);
        QTRY_VERIFY(selectedNeutral->property("checked").toBool());
        auto *liteOption = TestSupport::settingsItem(
            panel.bodyItem(), QStringLiteral("appearanceThemeOption_lite"));
        QVERIFY(liteOption);
        TestSupport::clickSetting(panel, liteOption);
        if (QTest::currentTestFailed())
            return;
        QTRY_COMPARE(ThemeManager::instance()->currentThemeId(), ThemeIds::defaultThemeId());
        QCOMPARE(ThemeManager::instance()->currentVariantId(), ThemeIds::lightModeId());
        QTRY_COMPARE(theme->property("selectedValue").toString(), ThemeIds::defaultThemeId());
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
        QCOMPARE(changed.get().appearance.themeId, ThemeIds::defaultThemeId());
        QCOMPARE(changed.get().appearance.themeMode, ThemeIds::lightModeId());
        QCOMPARE(changed.get().appearance.uiFontFamily, fontFamily);
        QFile config(appOptions->configPath());
        QVERIFY(config.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const auto saved = QJsonDocument::fromJson(config.readAll(), &error);
        config.close();
        QCOMPARE(error.error, QJsonParseError::NoError);
        const auto appearance = saved.object().value(QStringLiteral("appearance")).toObject();
        QCOMPARE(appearance.value(QStringLiteral("animationEnabled")).toBool(), enabled);
        QCOMPARE(appearance.value(QStringLiteral("animationTimeScale")).toDouble(), scale);
        QCOMPARE(appearance.value(QStringLiteral("themeId")).toString(),
                 ThemeIds::defaultThemeId());
        QCOMPARE(appearance.value(QStringLiteral("themeMode")).toString(),
                 ThemeIds::lightModeId());
        QCOMPARE(appearance.value(QStringLiteral("uiFontFamily")).toString(), fontFamily);
        QCOMPARE(appearance.value(QStringLiteral("graphicsBackend")).toString(),
                 QStringLiteral("software"));

        // The seconds-axis lane switch owns the same option the track-editor lane
        // menu writes, so toggling it here must persist immediately.
        panel.selectOption(AppOptionsGlobal::Editor);
        QTRY_COMPARE(panel.currentOption(), AppOptionsGlobal::Editor);
        auto *timeLane =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceShowTimeLane"));
        QVERIFY(timeLane);
        const auto timeLaneBefore = runtime.settings().getSettings().get().appearance.showTimeLane;
        QCOMPARE(timeLane->property("checked").toBool(), timeLaneBefore);
        TestSupport::clickSetting(panel, timeLane);
        QCOMPARE(runtime.settings().getSettings().get().appearance.showTimeLane, !timeLaneBefore);
        TestSupport::clickSetting(panel, timeLane);
        QCOMPARE(runtime.settings().getSettings().get().appearance.showTimeLane, timeLaneBefore);
        panel.selectOption(AppOptionsGlobal::General);
        QTRY_COMPARE(panel.currentOption(), AppOptionsGlobal::General);
        panel.close();
    }

    using Overrides = AppEnvironment::GraphicsBackendOverrides;
    const auto args = StartupArguments::parseArguments({QStringLiteral("--graphics-backend=auto")});
    QVERIFY(args.isValid());
    const auto forced = Overrides::fromEnvironment(args.graphicsBackend, {});
    AppOptionsDialog reopened({}, {.graphics = forced});
    openOptionsPage(reopened, AppOptionsGlobal::General);
    if (QTest::currentTestFailed())
        return;
    const auto [theme, themeMode, font] = controls(reopened);
    QVERIFY(theme);
    QVERIFY(themeMode);
    QVERIFY(font);
    QCOMPARE(theme->property("selectedValue").toString(), ThemeIds::defaultThemeId());
    QCOMPARE(themeMode->property("selectedValue").toString(), ThemeIds::lightModeId());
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
        GeneralPage page(&reopened, Overrides::fromEnvironment(std::nullopt, env));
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
