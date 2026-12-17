#include "tst_application_gui.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/EditorAutomationRuntimeStatus.h"
#include "Automation/Mcp/EditorMcpController.h"
#include "Bootstrap/SingleInstanceCoordinator.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/AutomationPage.h"
#include "UI/Dialogs/Options/Pages/InferencePage.h"
#include "Modules/Inference/ExecutionProvider.h"
#include "Modules/AutoRecover/AutoRecoverScheduler.h"
#include "Modules/AutoRecover/AutoRecoverStore.h"
#include "UI/Dialogs/Options/Pages/GeneralPage.h"
#include "UI/Dialogs/Options/Pages/AppearancePage.h"
#include "UI/Dialogs/Options/Pages/DeveloperPage.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Views/Common/LanguageComboBox.h"
#include "UI/Window/MainWindow.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsView.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "Utils/UiLanguageManager.h"

#include <lite/GUI/Controls/ComboBox.h>
#include <lite/GUI/Controls/PathEditor.h>
#include <lite/GUI/Controls/PathListWidget.h>
#include <lite/GUI/Controls/SwitchButton.h>
#include <lite/GUI/Controls/ToolButton.h>
#include <lite/GUI/Controls/FileSelector.h>
#include <lite/GUI/Controls/LineEdit.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/AutomationWire/McpProtocol.h>

#include <QApplication>
#include <QAbstractItemModel>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QLocale>
#include <QPointer>
#include <QTreeView>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSemaphore>
#include <QThreadPool>
#include <QTimer>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QScopedPointer>
#include <QSpinBox>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest/QTest>

#include <algorithm>
#include <memory>

using TestSupport::openOptionsPage;

namespace {
    void deferRestart(QWidget *page) {
        QPointer<RestartDialog> prompt;
        const auto findVisiblePrompt = [&] {
            for (auto *dialog : page->findChildren<RestartDialog *>()) {
                if (dialog->isVisible()) {
                    prompt = dialog;
                    return true;
                }
            }
            return false;
        };
        QTRY_VERIFY(findVisiblePrompt());
        const auto closePrompt = qScopeGuard([&] {
            if (prompt)
                prompt->reject();
        });
        Button *later = nullptr;
        for (auto *button : prompt->findChildren<Button *>()) {
            if (button->text() == RestartDialog::tr("Restart Later"))
                later = button;
        }
        QVERIFY(later);
        QSignalSpy rejected(prompt, &QDialog::rejected);
        QTest::mouseClick(later, Qt::LeftButton);
        QCOMPARE(rejected.size(), 1);
        QVERIFY(!prompt || !prompt->isVisible());
    }

    void replaceText(QLineEdit *editor, const QString &text) {
        QTest::mouseClick(editor, Qt::LeftButton);
        QTRY_VERIFY(editor->hasFocus());
        QApplication::clipboard()->setText(text);
        QTest::keySequence(editor, QKeySequence::SelectAll);
        QTest::keySequence(editor, QKeySequence::Paste);
        QCOMPARE(editor->text(), text);
    }

    void editAccessRoot(PathEditor *paths, const QString &path) {
        auto *list = paths->listWidget();
        QVERIFY(list->count() > 0);
        list->scrollToItem(list->item(0));
        QCoreApplication::processEvents();
        list->window()->activateWindow();
        QTRY_VERIFY(list->window()->isActiveWindow());
        const auto visibleRow =
            list->visualItemRect(list->item(0)).intersected(list->viewport()->rect());
        QVERIFY2(!visibleRow.isEmpty(), qPrintable(path));
        const auto position = visibleRow.center();
        QSignalSpy doubleClicked(list, &QAbstractItemView::doubleClicked);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseRelease(list->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        QVERIFY2(!doubleClicked.isEmpty(), qPrintable(path));
        QLineEdit *editor = nullptr;
        QTRY_VERIFY2(
            (editor = qobject_cast<QLineEdit *>(QApplication::focusWidget())) &&
                list->isAncestorOf(editor),
            qPrintable(QStringLiteral("Editing %1; focus widget: %2")
                           .arg(path, QApplication::focusWidget()
                                          ? QApplication::focusWidget()->metaObject()->className()
                                          : "none")));
        replaceText(editor, path);
        if (QTest::currentTestFailed())
            return;
        QSignalSpy changed(paths, &PathEditor::pathsChanged);
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_VERIFY(!changed.isEmpty());
    }

    void readSavedOptions(QJsonObject &options) {
        QFile config(appOptions->configPath());
        QVERIFY(config.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const auto saved = QJsonDocument::fromJson(config.readAll(), &error);
        QCOMPARE(error.error, QJsonParseError::NoError);
        QVERIFY(saved.isObject());
        options = saved.object();
    }

    void clickOption(AutomationPage *page, QWidget *control) {
        QVERIFY(control);
        page->ensureWidgetVisible(control);
        QTRY_VERIFY(control->isVisible());
        QVERIFY(control->isEnabled());
        QTest::mouseClick(control, Qt::LeftButton);
    }

    void selectComboIndex(ComboBox *combo, int index) {
        QVERIFY(combo);
        QVERIFY(index >= 0 && index < combo->count());
        QTest::mouseClick(combo, Qt::LeftButton);
        QTRY_VERIFY(combo->view()->isVisible());
        QTest::keyClick(combo->view(), Qt::Key_Home);
        for (int row = 0; row < index; ++row)
            QTest::keyClick(combo->view(), Qt::Key_Down);
        QTest::keyClick(combo->view(), Qt::Key_Return);
        QCOMPARE(combo->currentIndex(), index);
        QTRY_VERIFY(!combo->view()->isVisible());
        combo->window()->activateWindow();
        QTRY_VERIFY(combo->window()->isActiveWindow());
    }
}

void ApplicationGuiTests::experimentalSettingsPersistWhenRestartIsDeferred() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restore = qScopeGuard(
        [&] { QVERIFY(runtime.settings().updateDeveloper({}, settings.get().developer)); });
    auto initial = settings.get().developer;
    initial.editorRenderBackend = Automation::EditorRenderBackend::Legacy;
    QVERIFY(runtime.settings().updateDeveloper({}, initial));
    const auto before = runtime.documentVersion();
    const auto experimental =
        static_cast<int>(DeveloperOption::EditorRenderBackend::RhiExperimental);
    QPointer<QAbstractItemModel> engineStateModel;
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::DeveloperOptions);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<DeveloperPage *>();
        QVERIFY(page);
        auto *engineState = page->findChild<QTreeView *>();
        QVERIFY(engineState);
        engineStateModel = engineState->model();
        QVERIFY(engineStateModel);
        auto *backend = page->findChild<ComboBox *>("developerEditorRenderBackend");
        QVERIFY(backend);
        page->ensureWidgetVisible(backend);
        const auto config = appOptions->configPath();
        TestSupport::FileWriteBlocker writeFailure(config);
        QVERIFY(writeFailure.block());
        const auto modelBeforeFailure = TestSupport::projectSnapshot(*context->m_appModel);
        const auto *undoBeforeFailure = historyManager->nextUndoEntry();
        const auto rejectedIndex = backend->findData(experimental);
        QVERIFY(rejectedIndex >= 0);
        QTest::mouseClick(backend, Qt::LeftButton);
        QTRY_VERIFY(backend->view()->isVisible());
        QTest::keyClick(backend->view(), Qt::Key_Home);
        for (int row = 0; row < rejectedIndex; ++row)
            QTest::keyClick(backend->view(), Qt::Key_Down);
        QTest::keyClick(backend->view(), Qt::Key_Return);
        QCoreApplication::processEvents();
        QCOMPARE(appOptions->developer()->editorRenderBackend,
                 DeveloperOption::EditorRenderBackend::Legacy);
        QCOMPARE(backend->currentData().toInt(),
                 static_cast<int>(DeveloperOption::EditorRenderBackend::Legacy));
        for (auto *prompt : page->findChildren<RestartDialog *>())
            QVERIFY(!prompt->isVisible());

        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), modelBeforeFailure);
        QCOMPARE(historyManager->nextUndoEntry(), undoBeforeFailure);
        QVERIFY(QDir(config).isEmpty());
        QVERIFY(writeFailure.restore());
        page->ensureWidgetVisible(backend);
        const auto index = backend->findData(experimental);
        QVERIFY(index >= 0);
        QTest::mouseClick(backend, Qt::LeftButton);
        QTRY_VERIFY(backend->view()->isVisible());
        QTest::keyClick(backend->view(), Qt::Key_Home);
        for (int row = 0; row < index; ++row)
            QTest::keyClick(backend->view(), Qt::Key_Down);
        QTest::keyClick(backend->view(), Qt::Key_Return);
        deferRestart(page);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(static_cast<int>(appOptions->developer()->editorRenderBackend), experimental);
        panel.close();
    }
    QVERIFY(engineStateModel.isNull());
    AppOptions persisted;
    QCOMPARE(static_cast<int>(persisted.developer()->editorRenderBackend), experimental);
    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::DeveloperOptions);
    if (QTest::currentTestFailed())
        return;
    auto *page = reopened.findChild<DeveloperPage *>();
    QVERIFY(page);
    auto *backend = page->findChild<ComboBox *>("developerEditorRenderBackend");
    QVERIFY(backend);
    QCOMPARE(backend->currentData().toInt(), experimental);
    QVERIFY(!reopened.findChild<RestartDialog *>());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::generalSettingsKeepSeparateDefaultLyricsForEachLanguage() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    const auto before = runtime.documentVersion();
    const auto lyricEditor = [](GeneralPage *page) {
        for (auto *editor : page->findChildren<LineEdit *>()) {
            if (!qobject_cast<FileSelector *>(editor->parentWidget()))
                return editor;
        }
        return static_cast<LineEdit *>(nullptr);
    };
    const auto chooseLanguage = [](GeneralPage *page, LanguageComboBox *combo,
                                   const QString &language) {
        const auto index = combo->findData(language);
        QVERIFY(index >= 0);
        page->ensureWidgetVisible(combo);
        QTest::mouseClick(combo, Qt::LeftButton);
        QTRY_VERIFY(combo->view()->isVisible());
        QTest::keyClick(combo->view(), Qt::Key_Home);
        for (int row = 0; row < index; ++row)
            QTest::keyClick(combo->view(), Qt::Key_Down);
        QTest::keyClick(combo->view(), Qt::Key_Return);
        QCOMPARE(combo->currentLanguage(), language);
    };
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::General);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<GeneralPage *>();
        QVERIFY(page);
        auto *language = page->findChild<LanguageComboBox *>();
        auto *lyric = lyricEditor(page);
        QVERIFY(language && lyric);
        chooseLanguage(page, language, QStringLiteral("cmn"));
        auto concurrent = runtime.settings().getSettings().get().general;
        concurrent.defaultLyrics[QStringLiteral("cmn")] = QStringLiteral("external cmn");
        concurrent.defaultLyrics[QStringLiteral("eng")] = QStringLiteral("external eng");
        QVERIFY(runtime.settings().updateGeneral({}, concurrent));
        chooseLanguage(page, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(lyric->text(), QStringLiteral("external eng"));
        QCOMPARE(appOptions->general()->defaultLyrics, concurrent.defaultLyrics);
        const auto retained = runtime.settings().getSettings();
        QVERIFY(retained);
        const auto retainedLyric = lyric->text();
        const auto retainedModel = TestSupport::projectSnapshot(*context->m_appModel);
        const auto *retainedUndo = historyManager->nextUndoEntry();
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());
        replaceText(lyric, QStringLiteral("rejected default"));
        QTest::keyClick(lyric, Qt::Key_Return);
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().general, retained.get().general);
        QCOMPARE(lyric->text(), retainedLyric);
        QCOMPARE(language->currentLanguage(), QStringLiteral("eng"));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), retainedModel);
        QCOMPARE(historyManager->nextUndoEntry(), retainedUndo);
        QVERIFY(writeFailure.restore());
        chooseLanguage(page, language, QStringLiteral("cmn"));
        chooseLanguage(page, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(lyric->text(), retainedLyric);
        replaceText(lyric, QStringLiteral("doo"));
        QTest::keyClick(lyric, Qt::Key_Return);
        chooseLanguage(page, language, QStringLiteral("cmn"));
        if (QTest::currentTestFailed())
            return;
        replaceText(lyric, QStringLiteral("啦"));
        QTest::keyClick(lyric, Qt::Key_Return);
        chooseLanguage(page, language, QStringLiteral("eng"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(lyric->text(), QStringLiteral("doo"));
        QCOMPARE(appOptions->general()->defaultLyrics.value(QStringLiteral("cmn")),
                 QStringLiteral("啦"));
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
    auto *page = reopened.findChild<GeneralPage *>();
    QVERIFY(page);
    auto *language = page->findChild<LanguageComboBox *>();
    auto *lyric = lyricEditor(page);
    QVERIFY(language && lyric);
    QCOMPARE(lyric->text(), QStringLiteral("doo"));
    chooseLanguage(page, language, QStringLiteral("cmn"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(lyric->text(), QStringLiteral("啦"));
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
    auto *menuBar = window.findChild<MainMenuView *>();
    QVERIFY(menuBar);
    menuBar->setNativeMenuBar(false);
    window.show();
    QTRY_VERIFY(window.isActiveWindow());
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    view->hide();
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
        if (auto *menu = entry->menu()) {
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
    for (const auto option : {AppOptionsGlobal::Audio, AppOptionsGlobal::Midi,
                              AppOptionsGlobal::Inference, AppOptionsGlobal::General}) {
        openOptionsPage(panel, option);
        if (QTest::currentTestFailed())
            return;
    }
    auto *page = panel.findChild<GeneralPage *>();
    auto *tabs = panel.findChild<QListWidget *>("AppOptionsDialogTabListWidget");
    QVERIFY(page && tabs);
    auto *projectWindow = page->findChild<ComboBox *>("projectWindowMode");
    QVERIFY(projectWindow);
    using AppOptionsGlobal::ProjectWindowMode;
    QCOMPARE(projectWindow->currentData().value<ProjectWindowMode>(), ProjectWindowMode::Ask);
    projectWindow->setCurrentIndex(
        projectWindow->findData(QVariant::fromValue(ProjectWindowMode::CurrentWindow)));
    QCOMPARE(appOptions->general()->projectWindowMode, ProjectWindowMode::CurrentWindow);
    const auto selectedPage = tabs->currentRow();
    for (const auto &preference :
         {UiLanguageManager::SimplifiedChinese, UiLanguageManager::English}) {
        ComboBox *language = nullptr;
        for (auto *combo : page->findChildren<ComboBox *>()) {
            if (combo->findData(UiLanguageManager::English) >= 0 &&
                combo->findData(UiLanguageManager::SimplifiedChinese) >= 0)
                language = combo;
        }
        QVERIFY(language);
        const auto target = language->findData(preference);
        QPointer<QWidget> previousContent = page->widget();
        page->ensureWidgetVisible(language);
        QTest::mouseClick(language, Qt::LeftButton);
        QTRY_VERIFY(language->view()->isVisible());
        QTest::keyClick(language->view(), Qt::Key_Home);
        for (int index = 0; index < target; ++index)
            QTest::keyClick(language->view(), Qt::Key_Down);
        QTest::keyClick(language->view(), Qt::Key_Return);
        QTRY_COMPARE(languageManager.effectiveLanguageId(), preference);
        QTRY_VERIFY(previousContent.isNull());
        QCOMPARE(tabs->currentRow(), selectedPage);
        QCOMPARE(tabs->currentItem()->text(), AppOptionsDialog::tr("General"));
        QVERIFY(
            undo->text().startsWith(QCoreApplication::translate("MainMenuViewPrivate", "&Undo")));
        QCOMPARE(undo->shortcut(), QKeySequence(QStringLiteral("Ctrl+Z")));
        if (preference == UiLanguageManager::SimplifiedChinese)
            QVERIFY(undo->text() != englishUndo);
        else
            QCOMPARE(undo->text(), englishUndo);
        const auto qtCancel = QCoreApplication::translate("QPlatformTheme", "Cancel");
        QCOMPARE(qtCancel == englishQtCancel, preference == UiLanguageManager::English);
        LineEdit *lyric = nullptr;
        for (auto *editor : page->findChildren<LineEdit *>()) {
            if (!qobject_cast<FileSelector *>(editor->parentWidget()))
                lyric = editor;
        }
        QVERIFY(lyric);
        QCOMPARE(lyric->text(), QStringLiteral("retained lyric"));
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
    QTRY_VERIFY(window.isActiveWindow());
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    view->hide();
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
    const auto controls = [](AppearancePage *page) {
        QPair<ComboBox *, ComboBox *> result;
        for (auto *combo : page->findChildren<ComboBox *>()) {
            if (combo->findData(ThemeIds::lightThemePreferenceId()) >= 0)
                result.first = combo;
            else
                result.second = combo;
        }
        return result;
    };

    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Appearance);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<AppearancePage *>();
        QVERIFY(page);
        const auto [theme, font] = controls(page);
        QVERIFY(theme);
        QVERIFY(font);
        const auto configPath = appOptions->configPath();
        TestSupport::FileWriteBlocker writeFailure(configPath);
        QVERIFY(writeFailure.block());
        const auto retainedTheme = ThemeManager::instance()->currentThemeId();
        const auto retainedStyle = window.styleSheet();
        const auto rejectedTheme =
            retainedTheme == ThemeIds::themeIdForPreference(ThemeIds::lightThemePreferenceId())
                ? ThemeIds::darkThemePreferenceId()
                : ThemeIds::lightThemePreferenceId();
        page->ensureWidgetVisible(theme);
        QTest::mouseClick(theme, Qt::LeftButton);
        QTRY_VERIFY(theme->view()->isVisible());
        const auto rejectedIndex = theme->findData(rejectedTheme);
        QVERIFY(rejectedIndex >= 0);
        QTest::keyClick(theme->view(), Qt::Key_Home);
        for (int row = 0; row < rejectedIndex; ++row)
            QTest::keyClick(theme->view(), Qt::Key_Down);
        bool errorShown = false;
        QTimer::singleShot(0, page, [&] {
            if (auto *error = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                const auto dismiss = qScopeGuard([&] { error->accept(); });
                errorShown = true;
                QVERIFY(!error->text().isEmpty());
            }
        });
        QTest::keyClick(theme->view(), Qt::Key_Return);
        QCoreApplication::processEvents();
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().appearance, original);
        QCOMPARE(theme->currentData().toString(), original.themeId);
        QCOMPARE(ThemeManager::instance()->currentThemeId(), retainedTheme);
        QCOMPARE(window.styleSheet(), retainedStyle);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
        QCOMPARE(appStatus->activeClipId.get(), activeClip);
        QVERIFY(errorShown);
        QVERIFY(writeFailure.restore());
        QString darkStyle;
        for (const auto &preference :
             {ThemeIds::darkThemePreferenceId(), ThemeIds::lightThemePreferenceId()}) {
            page->ensureWidgetVisible(theme);
            selectComboIndex(theme, theme->findData(preference));
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(ThemeManager::instance()->currentThemeId(),
                     ThemeIds::themeIdForPreference(preference));
            QCOMPARE(window.styleSheet(), ThemeManager::instance()->styleSheet());
            QVERIFY(!window.styleSheet().isEmpty());
            if (preference == ThemeIds::darkThemePreferenceId())
                darkStyle = window.styleSheet();
            else
                QVERIFY(window.styleSheet() != darkStyle);
        }
        int fontIndex = -1;
        for (int index = 1; index < font->count(); ++index) {
            if (font->itemData(index).toString() != QApplication::font().family()) {
                fontIndex = index;
                break;
            }
        }
        QVERIFY(fontIndex > 0);
        fontFamily = font->itemData(fontIndex).toString();
        page->ensureWidgetVisible(font);
        const auto retainedFontSettings = runtime.settings().getSettings();
        QVERIFY(retainedFontSettings);
        const auto retainedFont = QApplication::font();
        QVERIFY(writeFailure.block());
        QTest::mouseClick(font, Qt::LeftButton);
        QTRY_VERIFY(font->view()->isVisible());
        QTest::keyClick(font->view(), Qt::Key_Home);
        for (int row = 0; row < fontIndex; ++row)
            QTest::keyClick(font->view(), Qt::Key_Down);
        QTest::keyClick(font->view(), Qt::Key_Return);
        const auto afterFontFailure = runtime.settings().getSettings();
        QVERIFY(afterFontFailure);
        QCOMPARE(afterFontFailure.get().appearance, retainedFontSettings.get().appearance);
        QCOMPARE(font->currentData().toString(),
                 retainedFontSettings.get().appearance.uiFontFamily);
        QCOMPARE(QApplication::font(), retainedFont);
        QVERIFY(writeFailure.restore());
        selectComboIndex(font, fontIndex);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(QApplication::font().family(), fontFamily);
        auto *animation = panel.findChild<SwitchButton *>("appearanceAnimationEnabled");
        auto *duration = panel.findChild<QLineEdit *>("appearanceAnimationTimeScale");
        QVERIFY(animation);
        QVERIFY(duration);
        page->ensureWidgetVisible(animation);
        QTRY_VERIFY(animation->isVisible());
        QTRY_VERIFY(duration->isVisible());
        QCOMPARE(animation->value(), original.animationEnabled);

        const auto retainedAppearance = runtime.settings().getSettings();
        QVERIFY(retainedAppearance);
        const auto retainedStyleForOptions = window.styleSheet();
        QVERIFY(writeFailure.block());
        auto *nativeFrame = panel.findChild<SwitchButton *>("appearanceNativeFrame");
        QVERIFY(nativeFrame);
        page->ensureWidgetVisible(nativeFrame);
        QTest::mouseClick(nativeFrame, Qt::LeftButton);
        QCOMPARE(nativeFrame->value(), retainedAppearance.get().appearance.useNativeFrame);
        QVERIFY(panel.findChildren<RestartDialog *>().isEmpty());
        page->ensureWidgetVisible(animation);
        QTest::mouseClick(animation, Qt::LeftButton);
        const auto afterOptionsFailure = runtime.settings().getSettings();
        QVERIFY(afterOptionsFailure);
        QCOMPARE(afterOptionsFailure.get().appearance, retainedAppearance.get().appearance);
        QCOMPARE(animation->value(), retainedAppearance.get().appearance.animationEnabled);
        QCOMPARE(window.styleSheet(), retainedStyleForOptions);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
        QCOMPARE(appStatus->activeClipId.get(), activeClip);
        QVERIFY(writeFailure.restore());
        QTest::mouseClick(animation, Qt::LeftButton);
        QCOMPARE(animation->value(), enabled);
        QTest::mouseClick(duration, Qt::LeftButton);
        QTRY_VERIFY(duration->hasFocus());
        QApplication::clipboard()->setText(QLocale().toString(scale));
        QTest::keySequence(duration, QKeySequence::SelectAll);
        QTest::keySequence(duration, QKeySequence::Paste);
        QCOMPARE(QLocale().toDouble(duration->text()), scale);
        QVERIFY(duration->hasAcceptableInput());
        QSignalSpy committed(duration, &QLineEdit::editingFinished);
        QTest::keyClick(duration, Qt::Key_Tab);
        QCOMPARE(committed.size(), 1);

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

        // The seconds-axis lane switch owns the same option the track-editor lane
        // menu writes, so toggling it here must persist immediately.
        auto *timeLane = panel.findChild<SwitchButton *>("appearanceShowTimeLane");
        QVERIFY(timeLane);
        page->ensureWidgetVisible(timeLane);
        const auto timeLaneBefore = runtime.settings().getSettings().get().appearance.showTimeLane;
        QCOMPARE(timeLane->value(), timeLaneBefore);
        QTest::mouseClick(timeLane, Qt::LeftButton);
        QCOMPARE(runtime.settings().getSettings().get().appearance.showTimeLane, !timeLaneBefore);
        QTest::mouseClick(timeLane, Qt::LeftButton);
        QCOMPARE(runtime.settings().getSettings().get().appearance.showTimeLane, timeLaneBefore);
        panel.close();
    }

    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Appearance);
    if (QTest::currentTestFailed())
        return;
    auto *page = reopened.findChild<AppearancePage *>();
    QVERIFY(page);
    const auto [theme, font] = controls(page);
    QVERIFY(theme);
    QVERIFY(font);
    QCOMPARE(theme->currentData().toString(), ThemeIds::lightThemePreferenceId());
    QCOMPARE(font->currentData().toString(), fontFamily);
    auto *animation = reopened.findChild<SwitchButton *>("appearanceAnimationEnabled");
    auto *duration = reopened.findChild<QLineEdit *>("appearanceAnimationTimeScale");
    QVERIFY(animation);
    QVERIFY(duration);
    QCOMPARE(animation->value(), enabled);
    QCOMPARE(QLocale().toDouble(duration->text()), scale);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(appStatus->selectedNotes.get(), selectedNotes);
    QCOMPARE(appStatus->activeClipId.get(), activeClip);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::automationAccessInputsPersistAndRejectMissingFolders() {
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto original = *appOptions->automation();
    const auto restore = qScopeGuard([&] {
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    const auto initialRoot = dataRoot.filePath(QStringLiteral("initial-access"));
    const auto selectedRoot = dataRoot.filePath(QStringLiteral("selected-access"));
    const auto missingRoot = dataRoot.filePath(QStringLiteral("missing-access"));
    QVERIFY(QDir().mkpath(initialRoot));
    QVERIFY(QDir().mkpath(selectedRoot));
    appOptions->automation()->accessRoots = {initialRoot};
    appOptions->automation()->controlLevel = AutomationOption::ControlLevel::L1;
    QVERIFY(appOptions->saveAndNotify(AppOptionsGlobal::Automation));
    const auto canonicalInitialRoot = QFileInfo(initialRoot).canonicalFilePath();

    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Automation);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<AutomationPage *>();
        auto *level = panel.findChild<ComboBox *>("automationControlLevel");
        auto *paths = panel.findChild<PathEditor *>("automationAccessRoots");
        QVERIFY(page);
        QVERIFY(level);
        QVERIFY(paths);
        page->ensureWidgetVisible(level);
        QTest::mouseClick(level, Qt::LeftButton);
        QTRY_VERIFY(level->view()->isVisible());
        QTest::keyClick(level->view(), Qt::Key_Home);
        QTest::keyClick(level->view(), Qt::Key_Down);
        QTest::keyClick(level->view(), Qt::Key_Down);
        QTest::keyClick(level->view(), Qt::Key_Return);
        QTRY_VERIFY(!level->view()->isVisible());
        QCOMPARE(appOptions->automation()->controlLevel, AutomationOption::ControlLevel::L3);
        QCOMPARE(level->currentData().toInt(),
                 static_cast<int>(AutomationOption::ControlLevel::L3));

        page->ensureWidgetVisible(paths);
        editAccessRoot(paths, missingRoot);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(appOptions->automation()->accessRoots, QStringList{canonicalInitialRoot});
        QCOMPARE(paths->paths(), QStringList{missingRoot});
        bool warningVisible = false;
        for (const auto *label : page->findChildren<QLabel *>())
            warningVisible |= label->isVisible() && label->text().contains(missingRoot);
        QVERIFY(warningVisible);

        editAccessRoot(paths, selectedRoot);
        if (QTest::currentTestFailed())
            return;
        const auto canonicalRoot = QFileInfo(selectedRoot).canonicalFilePath();
        QCOMPARE(appOptions->automation()->accessRoots, QStringList{canonicalRoot});
        QCOMPARE(paths->paths(), QStringList{canonicalRoot});
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        const auto automation = saved.value(QStringLiteral("automation")).toObject();
        QCOMPARE(automation.value(QStringLiteral("controlLevel")).toString(), QStringLiteral("l3"));
        QCOMPARE(automation.value(QStringLiteral("accessRoots")).toArray(),
                 QJsonArray{canonicalRoot});
        panel.close();
    }

    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    const auto *level = reopened.findChild<ComboBox *>("automationControlLevel");
    const auto *paths = reopened.findChild<PathEditor *>("automationAccessRoots");
    QVERIFY(level);
    QVERIFY(paths);
    QCOMPARE(level->currentData().toInt(), static_cast<int>(AutomationOption::ControlLevel::L3));
    QCOMPARE(paths->paths(), QStringList{QFileInfo(selectedRoot).canonicalFilePath()});
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::automationCustomToolsetInputsPersistAndExportPermissions() {
    const auto original = *appOptions->automation();
    const auto restore = qScopeGuard([&] {
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    auto *option = appOptions->automation();
    option->controlLevel = AutomationOption::ControlLevel::L1;
    option->customPermissions.clear();
    QVERIFY(appOptions->saveAndNotify(AppOptionsGlobal::Automation));
    const auto before = context->m_coreRuntime->documentVersion();
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Automation);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<AutomationPage *>();
        QVERIFY(page);
        auto *open = page->findChild<ToolButton *>("automationOpenToolsetButton");
        clickOption(page, open);
        if (QTest::currentTestFailed())
            return;
        // The intrinsic L0 layer is listed for reference only: always on, not
        // switchable, and never written to the custom permission set.
        for (const auto &intrinsicId :
             {QStringLiteral("application.get_info"), QStringLiteral("application.get_status"),
              QStringLiteral("application.request_exit"),
              QStringLiteral("application.request_restart")}) {
            auto *intrinsic = page->findChild<SwitchButton *>(
                QStringLiteral("automationCustomTool_%1").arg(intrinsicId));
            QVERIFY(intrinsic);
            QVERIFY(intrinsic->value());
            QVERIFY(!intrinsic->isEnabled());
            QVERIFY(!option->customPermissionEnabled(intrinsicId));
        }
        auto *expand = page->findChild<ToolButton *>("automationCustomToolGroupExpand_tracks");
        auto *group = page->findChild<SwitchButton *>("automationCustomToolGroupSwitch_tracks");
        auto *rename = page->findChild<SwitchButton *>("automationCustomTool_tracks.rename");
        auto *list = page->findChild<SwitchButton *>("automationCustomTool_tracks.list");
        auto *back = page->findChild<ToolButton *>("automationCloseToolsetButton");
        QVERIFY(group && rename && list && back);
        QVERIFY(!group->value());
        QVERIFY(!rename->isVisible());
        clickOption(page, expand);
        clickOption(page, group);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(rename->value() && list->value());
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        clickOption(page, rename);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(group->value());
        QVERIFY(!option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.list")));

        clickOption(page, back);
        auto *importLevel = page->findChild<Button *>("automationImportControlLevelButton");
        clickOption(page, importLevel);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(rename->value());
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        clickOption(page, open);
        clickOption(page, group);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!rename->value() && !list->value());
        clickOption(page, rename);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(group->value());
        QVERIFY(!list->value());
        clickOption(page, expand);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!rename->isVisible());
        clickOption(page, back);
        auto *level = page->findChild<ComboBox *>("automationControlLevel");
        clickOption(page, level);
        if (QTest::currentTestFailed())
            return;
        QTest::keyClick(level->view(), Qt::Key_End);
        QTest::keyClick(level->view(), Qt::Key_Return);
        QTRY_VERIFY(!level->view()->isVisible());
        QCOMPARE(option->controlLevel, AutomationOption::ControlLevel::Custom);
        QVERIFY(!importLevel->isEnabled());

        clickOption(page, page->findChild<Button *>("automationStdioConfigurationCopyButton"));
        if (QTest::currentTestFailed())
            return;
        QJsonParseError error;
        const auto config =
            QJsonDocument::fromJson(QApplication::clipboard()->text().toUtf8(), &error).object();
        QCOMPARE(error.error, QJsonParseError::NoError);
        QVERIFY(QFileInfo(config.value(QStringLiteral("command")).toString()).isAbsolute());
        const auto args = config.value(QStringLiteral("args")).toArray();
        QVERIFY(args.contains(QStringLiteral("--include-tool=id:tracks.rename")));
        QVERIFY(!args.contains(QStringLiteral("--include-tool=id:tracks.list")));
        const auto levelFlag = args.toVariantList().indexOf(QStringLiteral("--control-level"));
        QVERIFY(levelFlag >= 0 && levelFlag + 1 < args.size());
        QCOMPARE(args.at(levelFlag + 1).toString(), QStringLiteral("l0"));
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        AutomationOption loaded;
        loaded.load(saved.value(QStringLiteral("automation")).toObject());
        QCOMPARE(loaded.controlLevel, AutomationOption::ControlLevel::Custom);
        QVERIFY(loaded.customPermissionEnabled(QStringLiteral("tracks.rename")));
        QVERIFY(!loaded.customPermissionEnabled(QStringLiteral("tracks.list")));
    }
    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    auto *page = reopened.findChild<AutomationPage *>();
    QVERIFY(page);
    clickOption(page, page->findChild<ToolButton *>("automationOpenToolsetButton"));
    if (QTest::currentTestFailed())
        return;
    auto *rename = page->findChild<SwitchButton *>("automationCustomTool_tracks.rename");
    auto *list = page->findChild<SwitchButton *>("automationCustomTool_tracks.list");
    auto *group = page->findChild<SwitchButton *>("automationCustomToolGroupSwitch_tracks");
    QVERIFY(rename && list && group);
    QVERIFY(rename->value() && group->value());
    QVERIFY(!list->value());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::automationServerReconfigurationUpdatesAccessAndConnectionDetails() {
    using namespace Automation::AutomationRuntimeStatus;
    namespace Mcp = AutomationWire::Mcp;
    const auto original = *appOptions->automation();
    const auto oldState = qApp->property(StateProperty);
    const auto oldEndpoint = qApp->property(EndpointProperty);
    const auto oldError = qApp->property(ErrorProperty);
    const auto restore = qScopeGuard([&] {
        qApp->setProperty(StateProperty, oldState);
        qApp->setProperty(EndpointProperty, oldEndpoint);
        qApp->setProperty(ErrorProperty, oldError);
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer occupiedPort;
    QVERIFY(occupiedPort.listen(QHostAddress::LocalHost, 0));
    const auto port = occupiedPort.serverPort();
    auto *options = appOptions->automation();
    options->mcpEnabled = false;
    options->rpcEnabled = false;
    options->controlPort = port;
    options->accessRoots = {directory.path()};
    options->controlLevel = AutomationOption::ControlLevel::L1;
    options->customPermissions.clear();
    SingleInstanceCoordinator coordinator(directory.path(), QUuid::createUuid().toString());
    Automation::EditorMcpController controller(*context->m_coreRuntime, *appOptions, coordinator,
                                               AppHostMode::Gui, {});
    const auto before = context->m_coreRuntime->documentVersion();
    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    auto *page = panel.findChild<AutomationPage *>();
    QVERIFY(page);
    auto *endpointCopy = page->findChild<Button *>("automationStreamableHttpEndpointCopyButton");
    auto *configCopy = page->findChild<Button *>("automationStreamableHttpConfigurationCopyButton");
    auto *jsonRpcCopy = page->findChild<Button *>("automationJsonRpcEndpointCopyButton");
    auto *descriptionCopy = page->findChild<Button *>("automationOpenRpcUrlCopyButton");
    QVERIFY(jsonRpcCopy && descriptionCopy);
    auto *enabled = page->findChild<SwitchButton *>("automationMcpEnabled");
    auto *rpcEnabled = page->findChild<SwitchButton *>("automationRpcEnabled");
    auto *portEditor = page->findChild<QSpinBox *>();
    QVERIFY(enabled && rpcEnabled && portEditor);
    const auto configuredEndpoint = [&] {
        return QStringLiteral("http://127.0.0.1:%1/mcp").arg(options->controlPort);
    };
    const auto configuredNativeEndpoint = [&] {
        return QStringLiteral("http://127.0.0.1:%1/automation/v1").arg(options->controlPort);
    };
    const auto checkNativeCopies = [&] {
        clickOption(page, jsonRpcCopy);
        QCOMPARE(QApplication::clipboard()->text(), configuredNativeEndpoint());
        clickOption(page, descriptionCopy);
        QCOMPARE(QApplication::clipboard()->text(), configuredNativeEndpoint() + "/openrpc.json");
    };
    checkNativeCopies();
    clickOption(page, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QApplication::clipboard()->text(), configuredEndpoint());
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerDisabled);

    clickOption(page, enabled);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::Error);
    const auto error = controller.errorString();
    QVERIFY(!error.isEmpty());
    const auto visibleText = [page](const QString &text) {
        for (const auto *label : page->findChildren<QLabel *>()) {
            if (label->isVisible() && label->text() == text)
                return true;
        }
        return false;
    };
    QTRY_VERIFY(visibleText(AutomationPage::tr("Error")));
    QTRY_VERIFY(visibleText(error));
    occupiedPort.close();
    clickOption(page, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    clickOption(page, enabled);
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QVERIFY(!visibleText(error));
    QCOMPARE(qApp->property(EndpointProperty).toString(), configuredEndpoint());
    QVERIFY(controller.nativeEndpoint().isEmpty());

    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy);
    const auto checkRoutes = [&](const bool mcp, const bool rpc) {
        for (const bool native : {false, true}) {
            QNetworkRequest request{
                QUrl(native ? configuredNativeEndpoint() : configuredEndpoint())};
            request.setTransferTimeout(5000);
            request.setHeader(QNetworkRequest::ContentTypeHeader,
                              QStringLiteral("application/json"));
            request.setRawHeader("Accept", "application/json");
            const auto method = native ? QStringLiteral("application.get_status")
                                       : QString::fromLatin1(Mcp::ToolsListMethod);
            if (!native) {
                request.setRawHeader("Accept", "application/json, text/event-stream");
                request.setRawHeader("MCP-Protocol-Version", Mcp::ProtocolVersion);
                request.setRawHeader("Mcp-Method", Mcp::ToolsListMethod);
            }
            const auto message = Mcp::makeRequest(method, {}, {}, 1);
            const QScopedPointer<QNetworkReply> reply(
                network.post(request, QJsonDocument(message).toJson(QJsonDocument::Compact)));
            QTRY_VERIFY(reply->isFinished());
            QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                     (native ? rpc : mcp) ? 200 : 404);
        }
        QNetworkRequest description{QUrl(configuredNativeEndpoint() + "/openrpc.json")};
        description.setTransferTimeout(5000);
        description.setRawHeader("Accept", "application/json");
        const QScopedPointer<QNetworkReply> reply(network.get(description));
        QTRY_VERIFY(reply->isFinished());
        QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                 rpc ? 200 : 404);
    };
    checkRoutes(true, false);
    clickOption(page, rpcEnabled);
    QTRY_COMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    checkRoutes(true, true);
    clickOption(page, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    QVERIFY(qApp->property(EndpointProperty).toString().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QVERIFY(options->rpcEnabled && !options->mcpEnabled);
    checkNativeCopies();
    checkRoutes(false, true);
    clickOption(page, enabled);
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    checkRoutes(true, true);
    if (QTest::currentTestFailed())
        return;

    const auto checkTrackAccess = [&](const bool allowed) {
        QNetworkRequest request{QUrl(configuredEndpoint())};
        request.setTransferTimeout(5000);
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        request.setRawHeader("Accept", "application/json, text/event-stream");
        request.setRawHeader("MCP-Protocol-Version", Mcp::ProtocolVersion);
        request.setRawHeader("Mcp-Method", Mcp::ToolsCallMethod);
        request.setRawHeader("Mcp-Name", "tracks.list");
        const auto message = Mcp::makeRequest(
            QString::fromLatin1(Mcp::ToolsCallMethod),
            {
                {QStringLiteral("name"),      QStringLiteral("tracks.list")                },
                {QStringLiteral("arguments"),
                 QJsonObject{{QStringLiteral("document_id"), before.documentId.toString()}}}
        },
            {}, 1);
        const QScopedPointer<QNetworkReply> reply(
            network.post(request, QJsonDocument(message).toJson(QJsonDocument::Compact)));
        QTRY_VERIFY(reply->isFinished());
        QCOMPARE(reply->error(), QNetworkReply::NoError);
        const auto body = reply->readAll();
        const auto response = QJsonDocument::fromJson(body).object();
        QVERIFY2(response.contains(QStringLiteral("result")), body.constData());
        const auto result = response.value(QStringLiteral("result")).toObject();
        QCOMPARE(result.value(QStringLiteral("isError")).toBool(), !allowed);
        if (allowed) {
            QVERIFY2(result.value(QStringLiteral("structuredContent"))
                         .toObject()
                         .value(QStringLiteral("tracks"))
                         .isArray(),
                     body.constData());
        } else {
            QCOMPARE(result.value(QStringLiteral("structuredContent"))
                         .toObject()
                         .value(QStringLiteral("code"))
                         .toString(),
                     QStringLiteral("permission_denied"));
        }
        QNetworkRequest nativeRequest{QUrl(configuredNativeEndpoint())};
        nativeRequest.setHeader(QNetworkRequest::ContentTypeHeader,
                                QStringLiteral("application/json"));
        nativeRequest.setRawHeader("Accept", "application/json");
        const QJsonObject nativeMessage{
            {"jsonrpc", "2.0"                                                     },
            {"id",      1                                                         },
            {"method",  "tracks.list"                                             },
            {"params",  QJsonObject{{"document_id", before.documentId.toString()}}},
        };
        const QScopedPointer<QNetworkReply> nativeReply(network.post(
            nativeRequest, QJsonDocument(nativeMessage).toJson(QJsonDocument::Compact)));
        QTRY_VERIFY(nativeReply->isFinished());
        QCOMPARE(nativeReply->error(), QNetworkReply::NoError);
        const auto nativeResponse = QJsonDocument::fromJson(nativeReply->readAll()).object();
        QCOMPARE(nativeResponse.contains("result"), allowed);
        if (!allowed)
            QCOMPARE(nativeResponse.value("error")
                         .toObject()
                         .value("data")
                         .toObject()
                         .value("code")
                         .toString(),
                     QStringLiteral("permission_denied"));
    };
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;

    auto *level = page->findChild<ComboBox *>("automationControlLevel");
    QVERIFY(level);
    page->ensureWidgetVisible(level);
    selectComboIndex(level,
                     level->findData(static_cast<int>(AutomationOption::ControlLevel::Custom)));
    checkTrackAccess(false);
    if (QTest::currentTestFailed())
        return;
    clickOption(page, page->findChild<ToolButton *>("automationOpenToolsetButton"));
    clickOption(page, page->findChild<ToolButton *>("automationCustomToolGroupExpand_tracks"));
    clickOption(page, page->findChild<SwitchButton *>("automationCustomTool_tracks.list"));
    if (QTest::currentTestFailed())
        return;
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;
    clickOption(page, page->findChild<ToolButton *>("automationCloseToolsetButton"));

    QTcpServer nextPort;
    QVERIFY(nextPort.listen(QHostAddress::LocalHost, 0));
    const auto newPort = nextPort.serverPort();
    nextPort.close();
    clickOption(page, portEditor);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(portEditor->hasFocus());
    QApplication::clipboard()->setText(QString::number(newPort));
    QTest::keySequence(portEditor, QKeySequence::SelectAll);
    QTest::keySequence(portEditor, QKeySequence::Paste);
    QTest::keyClick(portEditor, Qt::Key_Return);
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    QTRY_COMPARE(qApp->property(EndpointProperty).toString(), configuredEndpoint());
    QCOMPARE(options->controlPort, newPort);
    QCOMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    checkNativeCopies();
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;
    QTcpServer releasedPort;
    QVERIFY(releasedPort.listen(QHostAddress::LocalHost, port));

    clickOption(page, configCopy);
    if (QTest::currentTestFailed())
        return;
    QJsonParseError parseError;
    const auto config =
        QJsonDocument::fromJson(QApplication::clipboard()->text().toUtf8(), &parseError).object();
    QCOMPARE(parseError.error, QJsonParseError::NoError);
    QCOMPARE(config.value(QStringLiteral("url")).toString(), configuredEndpoint());
    clickOption(page, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QApplication::clipboard()->text(), configuredEndpoint());
    clickOption(page, rpcEnabled);
    QTRY_VERIFY(controller.nativeEndpoint().isEmpty());
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    checkRoutes(true, false);
    clickOption(page, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    QVERIFY(qApp->property(EndpointProperty).toString().isEmpty());
    QVERIFY(controller.nativeEndpoint().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server disabled")));
    QTcpServer stoppedPort;
    QVERIFY(stoppedPort.listen(QHostAddress::LocalHost, newPort));
    stoppedPort.close();
    clickOption(page, rpcEnabled);
    QTRY_COMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerDisabled);
    checkRoutes(false, true);
    clickOption(page, rpcEnabled);
    QTRY_VERIFY(controller.nativeEndpoint().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server disabled")));
    QVERIFY(stoppedPort.listen(QHostAddress::LocalHost, newPort));

    Button *randomize = nullptr;
    for (auto *button : page->findChildren<Button *>()) {
        if (button->text() == AutomationPage::tr("Randomize"))
            randomize = button;
    }
    clickOption(page, randomize);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(options->controlPort != newPort);
    checkNativeCopies();
    clickOption(page, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QApplication::clipboard()->text(), configuredEndpoint());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::inferenceProviderSelectionDetectsDevicesAndDefersRestart() {
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto restore = qScopeGuard(
        [&] { QVERIFY(runtime.settings().updateInference({}, snapshot.get().inference)); });
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const auto version = runtime.documentVersion();
    const auto effective = ExecutionProviderUtils::effective();
    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    auto *page = panel.findChild<InferencePage *>();
    auto *provider = panel.findChild<ComboBox *>("inferenceExecutionProvider");
    auto *devices = panel.findChild<ComboBox *>("inferenceDevice");
    QVERIFY(page && provider && devices);
    QCOMPARE(provider->currentText(), QStringLiteral("CPU"));
    const auto publicSettings =
        runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
    QVERIFY(publicSettings && publicSettings.get().computeDevice);
    const auto &candidates = publicSettings.get().computeDevice->providerCandidates;
    QString gpuProvider;
    for (const auto option : {ExecutionProvider::DirectML, ExecutionProvider::Cuda}) {
        const auto name = ExecutionProviderUtils::toString(option);
        const auto available = ExecutionProviderUtils::availableInBuild(option);
        const auto candidate = std::find_if(candidates.cbegin(), candidates.cend(),
                                            [&](const auto &value) { return value.id == name; });
        QVERIFY(candidate != candidates.cend());
        QCOMPARE(candidate->available, available);
        QCOMPARE(provider->findText(name) >= 0, available);
        if (available) {
            if (gpuProvider.isEmpty())
                gpuProvider = name;
        } else {
            QVERIFY(!candidate->unavailableReason.isEmpty());
            const auto rejected =
                runtime.settings().updateComputeDevice({}, {.executionProvider = name});
            QVERIFY(!rejected);
            QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::InvalidArgument);
            QCOMPARE(rejected.getError().fieldPath, QStringLiteral("execution_provider"));
            const auto unchanged = runtime.settings().getSettings();
            QVERIFY(unchanged);
            QCOMPARE(unchanged.get(), snapshot.get());
        }
    }
    const auto chooseProvider = [&](const QString &name) {
        page->ensureWidgetVisible(provider);
        const auto index = provider->findText(name);
        QVERIFY(index >= 0);
        QTest::mouseClick(provider, Qt::LeftButton);
        QTRY_VERIFY(provider->view()->isVisible());
        QTest::keyClick(provider->view(), Qt::Key_Home);
        for (int row = 0; row < index; ++row)
            QTest::keyClick(provider->view(), Qt::Key_Down);
        QTest::keyClick(provider->view(), Qt::Key_Return);
        deferRestart(page);
    };
    if (!gpuProvider.isEmpty()) {
        chooseProvider(gpuProvider);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY_WITH_TIMEOUT(
            devices->isEnabled() || provider->currentText() == QStringLiteral("CPU"), 10000);
        if (devices->isEnabled()) {
            page->ensureWidgetVisible(devices);
            selectComboIndex(devices, 1);
            if (QTest::currentTestFailed())
                return;
            QVERIFY(!appOptions->inference()->selectedGpuId.isEmpty());
            QVERIFY(appOptions->inference()->selectedGpuIndex >= 0);
            AppOptions persisted;
            QCOMPARE(persisted.inference()->selectedGpuId, appOptions->inference()->selectedGpuId);
            selectComboIndex(devices, 0);
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(appOptions->inference()->selectedGpuIndex, -1);
            QVERIFY(appOptions->inference()->selectedGpuId.isEmpty());
            chooseProvider(QStringLiteral("CPU"));
            if (QTest::currentTestFailed())
                return;
        }
    }
    QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
    QVERIFY(!devices->isVisible() || !devices->isEnabled());
    AppOptions persisted;
    QCOMPARE(persisted.inference()->executionProvider, QStringLiteral("CPU"));
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QCOMPARE(runtime.documentVersion(), version);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::gpuDetectionFiltersDevicesAndDiscardsStaleReplies_data() {
    QTest::addColumn<bool>("noUsableDevices");
    QTest::addColumn<bool>("switchToCpu");
    QTest::newRow("filter-and-restore-selected-id") << false << false;
    QTest::newRow("no-usable-device-falls-back-to-cpu") << true << false;
    QTest::newRow("ignore-gpu-result-after-selecting-cpu") << false << true;
}

void ApplicationGuiTests::gpuDetectionFiltersDevicesAndDiscardsStaleReplies() {
    QFETCH(bool, noUsableDevices);
    QFETCH(bool, switchToCpu);
    QString gpuProvider;
    for (const auto provider : {ExecutionProvider::DirectML, ExecutionProvider::Cuda}) {
        if (ExecutionProviderUtils::availableInBuild(provider)) {
            gpuProvider = ExecutionProviderUtils::toString(provider);
            break;
        }
    }
    if (gpuProvider.isEmpty())
        QSKIP("This build has no GPU execution provider for the device selection page");

    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    const auto version = runtime.documentVersion();
    const auto document = TestSupport::projectSnapshot(*context->m_appModel);
    const auto effective = ExecutionProviderUtils::effective();
    const auto publicBefore =
        runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
    QVERIFY(publicBefore && publicBefore.get().computeDevice);
    const auto effectiveDevice = publicBefore.get().computeDevice->effective;
    const auto verifyDeferredDevice = [&](const GpuInfo &gpu) {
        const auto current =
            runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
        QVERIFY(current && current.get().computeDevice);
        const auto &device = *current.get().computeDevice;
        QCOMPARE(device.configured.executionProvider, gpuProvider);
        QCOMPARE(device.configured.gpuIndex, gpu.index);
        QCOMPARE(device.configured.gpuId, gpu.deviceId);
        QCOMPARE(device.effective, effectiveDevice);
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("execution_provider")));
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("gpu_index")));
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("gpu_id")));
    };
    const auto *undo = historyManager->nextUndoEntry();
    const auto low = GpuInfo{3, QStringLiteral("Low-memory test device"),
                             QStringLiteral("55556666"), 512ULL * 1024 * 1024};
    const auto selected = GpuInfo{27, QStringLiteral("Selected test device"),
                                  QStringLiteral("11112222"), 16ULL * 1024 * 1024 * 1024};
    const auto alternate = GpuInfo{12, QStringLiteral("Alternate test device"),
                                   QStringLiteral("33334444"), 8ULL * 1024 * 1024 * 1024};
    const QList<GpuInfo> listed =
        noUsableDevices ? QList<GpuInfo>{low} : QList<GpuInfo>{low, alternate, selected};
    QSemaphore entered;
    QSemaphore release;
    QString requestedProvider;
    std::unique_ptr<InferencePage> page;
    const auto cleanup = qScopeGuard([&] {
        release.release();
        QThreadPool::globalInstance()->waitForDone();
        if (page)
            page->close();
        page.reset();
        QVERIFY(runtime.settings().updateInference({}, original.get().inference));
    });
    auto configured = original.get().inference;
    configured.executionProvider = QStringLiteral("CPU");
    configured.selectedGpuId = selected.deviceId;
    configured.selectedGpuIndex = 99;
    QVERIFY(runtime.settings().updateInference({}, configured));
    page = std::make_unique<InferencePage>(nullptr, [&](const QString &provider) {
        requestedProvider = provider;
        entered.release();
        release.acquire();
        return listed;
    });
    page->resize(850, 650);
    page->show();
    auto *provider = page->findChild<ComboBox *>("inferenceExecutionProvider");
    auto *devices = page->findChild<ComboBox *>("inferenceDevice");
    QVERIFY(provider && devices);
    QFutureWatcher<QList<GpuInfo>> *watcher = nullptr;
    for (auto *candidate : page->findChildren<QFutureWatcherBase *>()) {
        if (auto *gpuWatcher = dynamic_cast<QFutureWatcher<QList<GpuInfo>> *>(candidate))
            watcher = gpuWatcher;
    }
    QVERIFY(watcher);
    QSignalSpy delivered(watcher, &QFutureWatcherBase::finished);
    QCOMPARE(provider->currentText(), QStringLiteral("CPU"));
    page->ensureWidgetVisible(provider);
    selectComboIndex(provider, provider->findText(gpuProvider));
    deferRestart(page.get());
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE_WITH_TIMEOUT(entered.available(), 1, 10000);
    entered.acquire();
    QCOMPARE(requestedProvider, gpuProvider);
    QCOMPARE(provider->currentText(), gpuProvider);
    QVERIFY(!devices->isEnabled());
    if (switchToCpu) {
        page->ensureWidgetVisible(provider);
        selectComboIndex(provider, provider->findText(QStringLiteral("CPU")));
        deferRestart(page.get());
        if (QTest::currentTestFailed())
            return;
    }
    release.release();
    QTRY_COMPARE_WITH_TIMEOUT(delivered.size(), 1, 10000);
    if (switchToCpu || noUsableDevices) {
        QCOMPARE(provider->currentText(), QStringLiteral("CPU"));
        QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
        QVERIFY(!devices->isEnabled());
        if (switchToCpu)
            QVERIFY(!devices->isVisible());
    } else {
        QVERIFY(devices->isEnabled());
        QCOMPARE(devices->currentData(Qt::UserRole).value<GpuInfo>().deviceId, selected.deviceId);
        QVERIFY(devices->currentText().contains(selected.description));
        int alternateIndex = -1;
        for (int index = 0; index < devices->count(); ++index) {
            const auto info = devices->itemData(index, Qt::UserRole).value<GpuInfo>();
            QVERIFY(info.deviceId != low.deviceId);
            if (info.deviceId == alternate.deviceId)
                alternateIndex = index;
        }
        QVERIFY(alternateIndex >= 0);
        page->ensureWidgetVisible(devices);
        const auto retainedDevice = runtime.settings().getSettings();
        QVERIFY(retainedDevice);
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());
        QTest::mouseClick(devices, Qt::LeftButton);
        QTRY_VERIFY(devices->view()->isVisible());
        QTest::keyClick(devices->view(), Qt::Key_Home);
        for (int row = 0; row < alternateIndex; ++row)
            QTest::keyClick(devices->view(), Qt::Key_Down);
        QTest::keyClick(devices->view(), Qt::Key_Return);
        const auto afterDeviceFailure = runtime.settings().getSettings();
        QVERIFY(afterDeviceFailure);
        QCOMPARE(afterDeviceFailure.get().inference.selectedGpuId,
                 retainedDevice.get().inference.selectedGpuId);
        QCOMPARE(afterDeviceFailure.get().inference.selectedGpuIndex,
                 retainedDevice.get().inference.selectedGpuIndex);
        QCOMPARE(devices->currentData(Qt::UserRole).value<GpuInfo>().deviceId, selected.deviceId);
        QCOMPARE(runtime.documentVersion(), version);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), document);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        QVERIFY(writeFailure.restore());
        selectComboIndex(devices, alternateIndex);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(appOptions->inference()->selectedGpuId, alternate.deviceId);
        QCOMPARE(appOptions->inference()->selectedGpuIndex, alternate.index);
        verifyDeferredDevice(alternate);
        if (QTest::currentTestFailed())
            return;
        AppOptions persisted;
        QCOMPARE(persisted.inference()->selectedGpuId, alternate.deviceId);
        QCOMPARE(persisted.inference()->selectedGpuIndex, alternate.index);
        selectComboIndex(devices, 0);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(appOptions->inference()->selectedGpuId.isEmpty());
        QCOMPARE(appOptions->inference()->selectedGpuIndex, -1);
    }
    AppOptions persisted;
    QCOMPARE(persisted.inference()->executionProvider, provider->currentText());
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), document);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
}

void ApplicationGuiTests::inferenceInputsPersistAcrossReopening() {
    QTRY_COMPARE(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready);
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().inference;
    const auto restore = qScopeGuard([&] { runtime.settings().updateInference({}, original); });
    const auto steps = original.samplingSteps == 37 ? 23 : 37;
    const auto autoStart = !original.autoStartInference;
    const auto cpuVocoder = !original.runVocoderOnCpu;
    const auto effective = ExecutionProviderUtils::effective();
    const auto publicBefore = runtime.settings().queryPublicSettings({QStringLiteral("render")});
    QVERIFY(publicBefore && publicBefore.get().render);
    const auto effectiveRender = publicBefore.get().render->effective;
    const auto verifyDeferredRender = [&] {
        const auto current = runtime.settings().queryPublicSettings({QStringLiteral("render")});
        QVERIFY(current && current.get().render);
        const auto &render = *current.get().render;
        QCOMPARE(render.configured.samplingSteps, steps);
        QCOMPARE(render.effective.samplingSteps, steps);
        QCOMPARE(render.configured.autoStartInference, autoStart);
        QCOMPARE(render.effective.autoStartInference, autoStart);
        QCOMPARE(render.configured.runVocoderOnCpu, cpuVocoder);
        QCOMPARE(render.effective.runVocoderOnCpu, effectiveRender.runVocoderOnCpu);
        QCOMPARE(render.restartRequiredFields, QStringList{QStringLiteral("run_vocoder_on_cpu")});
    };

    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Inference);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<InferencePage *>();
        auto *sampling = panel.findChild<ComboBox *>("inferenceSamplingSteps");
        auto *automatic = panel.findChild<SwitchButton *>("inferenceAutoStart");
        auto *vocoder = panel.findChild<SwitchButton *>("inferenceRunVocoderOnCpu");
        QVERIFY(page);
        QVERIFY(sampling);
        QVERIFY(automatic);
        QVERIFY(vocoder);
        QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());
        page->ensureWidgetVisible(automatic);
        QTest::mouseClick(automatic, Qt::LeftButton);
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().inference.autoStartInference, original.autoStartInference);
        QCOMPARE(automatic->value(), original.autoStartInference);
        page->ensureWidgetVisible(vocoder);
        QTest::mouseClick(vocoder, Qt::LeftButton);
        QCOMPARE(vocoder->value(), original.runVocoderOnCpu);
        QVERIFY(page->findChildren<RestartDialog *>().isEmpty());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(writeFailure.restore());
        page->ensureWidgetVisible(sampling);
        QTest::mouseClick(sampling->lineEdit(), Qt::LeftButton);
        QTRY_VERIFY(sampling->lineEdit()->hasFocus());
        QTest::keySequence(sampling->lineEdit(), QKeySequence::SelectAll);
        QTest::keyClick(sampling->lineEdit(), Qt::Key_Backspace);
        QCOMPARE(sampling->currentText(), QString{});
        const auto whileTyping = runtime.settings().getSettings();
        QVERIFY(whileTyping);
        QCOMPARE(whileTyping.get().inference.samplingSteps, original.samplingSteps);
        QTest::keyClicks(sampling->lineEdit(), QLocale().toString(steps));
        QCOMPARE(sampling->currentText(), QLocale().toString(steps));
        QTest::keyClick(sampling->lineEdit(), Qt::Key_Tab);
        page->ensureWidgetVisible(automatic);
        QTest::mouseClick(automatic, Qt::LeftButton);
        QCOMPARE(automatic->value(), autoStart);
        page->ensureWidgetVisible(vocoder);
        QTest::mouseClick(vocoder, Qt::LeftButton);
        deferRestart(page);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(vocoder->value(), cpuVocoder);

        const auto changed = runtime.settings().getSettings();
        QVERIFY(changed);
        QCOMPARE(changed.get().inference.samplingSteps, steps);
        QCOMPARE(changed.get().inference.autoStartInference, autoStart);
        QCOMPARE(changed.get().inference.runVocoderOnCpu, cpuVocoder);
        verifyDeferredRender();
        if (QTest::currentTestFailed())
            return;
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        const auto inference = saved.value(QStringLiteral("inference")).toObject();
        QCOMPARE(inference.value(QStringLiteral("samplingSteps")).toInt(), steps);
        QCOMPARE(inference.value(QStringLiteral("autoStartInfer")).toBool(), autoStart);
        QCOMPARE(inference.value(QStringLiteral("runVocoderOnCpu")).toBool(), cpuVocoder);
        panel.close();
    }

    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    const auto *sampling = reopened.findChild<ComboBox *>("inferenceSamplingSteps");
    const auto *automatic = reopened.findChild<SwitchButton *>("inferenceAutoStart");
    const auto *vocoder = reopened.findChild<SwitchButton *>("inferenceRunVocoderOnCpu");
    QVERIFY(sampling);
    QVERIFY(automatic);
    QVERIFY(vocoder);
    QCOMPARE(QLocale().toInt(sampling->currentText()), steps);
    QCOMPARE(automatic->value(), autoStart);
    QCOMPARE(vocoder->value(), cpuVocoder);
    verifyDeferredRender();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::cacheCleanupRequiresConfirmationAndRefreshesThePage() {
    QTRY_COMPARE(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready);
    QTemporaryDir cacheDirectory;
    QVERIFY(cacheDirectory.isValid());
    const auto originalDirectory = appOptions->inference()->cacheDirectory;
    const auto restore =
        qScopeGuard([&] { appOptions->inference()->cacheDirectory = originalDirectory; });
    appOptions->inference()->cacheDirectory = cacheDirectory.path();
    const auto cachePath = cacheDirectory.filePath(
        QStringLiteral("infer-duration-output-%1.json").arg(QString(40, QLatin1Char('a'))));
    const auto otherPath = cacheDirectory.filePath(QStringLiteral("user-note.txt"));
    for (const auto &path : {cachePath, otherPath}) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("test data"), qint64(9));
    }

    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    auto *page = panel.findChild<InferencePage *>();
    auto *clean = panel.findChild<Button *>("inferenceCleanCache");
    auto *refresh = panel.findChild<Button *>("inferenceScanCache");
    auto *stats = panel.findChild<QLabel *>("inferenceCacheStats");
    QVERIFY(page);
    QVERIFY(clean);
    QVERIFY(refresh);
    QVERIFY(stats);
    QTRY_VERIFY(refresh->isEnabled());
    QTRY_VERIFY(clean->isEnabled());
    const auto scannedText = stats->text();
    QVERIFY(!scannedText.isEmpty());
    page->ensureWidgetVisible(clean);

    const auto respondToConfirmation = [&](const bool accept) {
        bool responded = false;
        QTimer respond;
        respond.setSingleShot(true);
        connect(&respond, &QTimer::timeout, &panel, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *dialog = qobject_cast<MessageDialog *>(modal);
            if (!dialog && modal)
                modal->reject();
            QVERIFY(dialog);
            const auto closeOnFailure = qScopeGuard([&] {
                if (!responded)
                    dialog->reject();
            });
            const auto label = InferencePage::tr(accept ? "Clean Up" : "Cancel");
            for (auto *button : dialog->findChildren<Button *>()) {
                if (button->text() == label) {
                    QTest::mouseClick(button, Qt::LeftButton);
                    responded = true;
                    break;
                }
            }
            QVERIFY(responded);
        });
        respond.start(0);
        QTest::mouseClick(clean, Qt::LeftButton);
        respond.stop();
        QVERIFY(responded);
    };

    respondToConfirmation(false);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QFileInfo::exists(cachePath));
    QVERIFY(QFileInfo::exists(otherPath));
    QCOMPARE(stats->text(), scannedText);
    QVERIFY(clean->isEnabled());

    respondToConfirmation(true);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!QFileInfo::exists(cachePath));
    QTRY_VERIFY(refresh->isEnabled());
    QTRY_COMPARE(stats->text(), InferencePage::tr("No cache files"));
    QVERIFY(!clean->isEnabled());
    QVERIFY(QFileInfo::exists(otherPath));
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::enablingRecoveryProtectsUnsavedWork() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    auto general = settings.get().general;
    const auto restoreOptions = qScopeGuard(
        [&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    // Snapshots have to happen inside the test instead of thirty seconds later.
    scheduler->setTimings(20, 20, 5);
    const auto restoreTimings = qScopeGuard([scheduler] { scheduler->setTimings(30000, 300000, 1000); });

    general.autoRecoveryEnabled = false;
    QVERIFY(runtime.settings().updateGeneral({}, general));

    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Unsaved work");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, track));
    QVERIFY(!historyManager->isOnSavePoint());
    // Nothing may be written while the option is off, even with the short test timings.
    QTest::qWait(200);
    QVERIFY(AutoRecover::pendingBackups().isEmpty());

    // Switching the option back on has to protect the work that is already unsaved.
    general.autoRecoveryEnabled = true;
    QVERIFY(runtime.settings().updateGeneral({}, general));
    QTRY_VERIFY_WITH_TIMEOUT(!AutoRecover::pendingBackups().isEmpty(), 5000);
}

// Returning to the save point must not adopt changes another program made to the project file: the
// baseline belongs to the last load or save, so a later crash still detaches from that file.
void ApplicationGuiTests::undoToSavePointKeepsTheSavedFileBaseline() {
    auto &runtime = *context->m_coreRuntime;
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    scheduler->setTimings(20, 20, 5);
    const auto restoreTimings =
        qScopeGuard([scheduler] { scheduler->setTimings(30000, 300000, 1000); });

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto projectPath = directory.filePath(QStringLiteral("Baseline.dspx"));
    QVERIFY(runtime.documents().saveDocument(commandContext(), projectPath));
    QVERIFY(historyManager->isOnSavePoint());
    const auto savedSize = QFileInfo(projectPath).size();
    QVERIFY(savedSize > 0);

    Automation::TrackDraftDto firstEdit;
    firstEdit.name = QStringLiteral("First edit");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, firstEdit));
    QVERIFY(!historyManager->isOnSavePoint());

    // Another program rewrites the project file while this document stays open.
    {
        QFile file(projectPath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QVERIFY(file.write(QByteArrayLiteral("{}")) == 2);
    }
    QVERIFY(QFileInfo(projectPath).size() != savedSize);

    historyManager->undo();
    QVERIFY(historyManager->isOnSavePoint());
    // The transition back to the save point is where the file used to be read again.
    QTest::qWait(100);

    Automation::TrackDraftDto secondEdit;
    secondEdit.name = QStringLiteral("Second edit");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, secondEdit));
    QTRY_VERIFY_WITH_TIMEOUT(!AutoRecover::pendingBackups().isEmpty(), 5000);
    const auto backups = AutoRecover::pendingBackups();
    const auto written = std::find_if(backups.cbegin(), backups.cend(), [&](const auto &metadata) {
        return QFileInfo(metadata.originalPath).fileName() == QFileInfo(projectPath).fileName();
    });
    QVERIFY(written != backups.cend());
    QVERIFY(written->hasBaseline);
    QCOMPARE(written->baselineSize, savedSize);
}
