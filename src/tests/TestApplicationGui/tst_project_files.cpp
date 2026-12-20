#include "tst_application_gui.h"
#include "MainWindowInputs.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/TrackController.h"
#include "Controller/ClipController.h"
#include "Controller/UndoRedoController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Import/DocumentImportController.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "Controller/EditorViewController.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/ActionButtonsView.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Views/MainTitleBar/ProjectPopupWindow.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/MainWindow.h"
#include "UI/Utils/QuickMenu.h"

#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/History/HistoryManager.h>
#include <lite/History/ActionSequence.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectConverters/MidiConverter.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QGuiApplication>
#include <QAction>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QClipboard>
#include <QCursor>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSignalSpy>
#include <QQuickItem>
#include <QQmlProperty>
#include "../TestSupport/MainMenuControls.h"
#include <QQuickView>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>
#include <QScreen>
#include <QtTest/QTest>

#include <cmath>

using TestSupport::MainWindowFixture;
using TestSupport::MenuInput;
using TestSupport::activateMainMenuAction;
using TestSupport::clickMenuRow;
using TestSupport::openMainMenu;
using TestSupport::typeTrackName;

namespace {
    void createDroppedProject(const QString &path) {
        AppModel source;
        auto *track = new Track;
        track->setName(QStringLiteral("Dropped track"));
        auto *clip = new SingingClip;
        clip->setLength(1920);
        clip->setClipLen(1920);
        auto *note = new Note(clip);
        note->setLocalStart(0);
        note->setLength(480);
        note->setKeyIndex(64);
        note->setLyric(QStringLiteral("la"));
        clip->insertNote(note);
        track->insertClip(clip);
        QVERIFY(source.appendTrack(track));
        DspxProjectConverter converter;
        QString error;
        QVERIFY2(converter.save(path, &source, error), qPrintable(error));
    }

    void dropFiles(QObject &receiver, const QList<QUrl> &urls, QPoint position = {20, 20}) {
        QMimeData mime;
        mime.setUrls(urls);
        QDragEnterEvent enter(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QGuiApplication::sendEvent(&receiver, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QGuiApplication::sendEvent(&receiver, &drop);
        QVERIFY(drop.isAccepted());
    }
}

void ApplicationGuiTests::recentProjectsMenuRemovesMissingFilesAndClearsTheList() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto existing = directory.filePath(QStringLiteral("recent.dspx"));
    const auto missing = directory.filePath(QStringLiteral("removed.dspx"));
    createDroppedProject(existing);
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, original.get().general)); });
    QVERIFY(runtime.settings().clearRecentProjectFiles({}));
    QVERIFY(runtime.settings().addRecentProjectFile({}, existing));
    QVERIFY(runtime.settings().addRecentProjectFile({}, missing));
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto *bar = host.window->menuView();
    QVERIFY(bar);
    QuickMenu *file = nullptr;
    QuickMenu *recent = nullptr;
    for (auto *action : bar->actions()) {
        auto *parent = QuickMenu::fromAction(action);
        if (!parent)
            continue;
        for (auto *entry : parent->actions()) {
            if (auto *submenu = QuickMenu::fromAction(entry); submenu &&
                submenu->title() ==
                    QCoreApplication::translate("MainMenuViewPrivate", "Recent Projects")) {
                file = parent;
                recent = submenu;
            }
        }
    }
    QVERIFY(file && recent);
    const auto openRecent = [&] {
        openMainMenu(*bar, *file);
        if (!QTest::currentTestFailed())
            clickMenuRow(*bar, *file, *recent->menuAction());
    };
    const auto clickRecent = [&](const QString &path) {
        openRecent();
        if (QTest::currentTestFailed())
            return;
        QAction *choice = nullptr;
        for (auto *action : recent->actions()) {
            if (action->data().toString() == path)
                choice = action;
        }
        QVERIFY(choice && choice->isEnabled());
        clickMenuRow(*bar, *recent, *choice);
    };
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undo = historyManager->nextUndoEntry();
    QSignalSpy changed(documentWorkflowController,
                       &DocumentWorkflowController::recentProjectFilesChanged);
    clickRecent(missing);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QCOMPARE(documentWorkflowController->recentProjectFiles(), QStringList{existing});
    QCOMPARE(changed.size(), 1);
    QVERIFY(!QGuiApplication::modalWindow());
    clickRecent(existing);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!documentWorkflowController->busy());
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(existing).canonicalFilePath());
    QVERIFY(runtime.documentVersion().documentId != before.documentId);
    QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Dropped track"));
    const auto opened = runtime.documentVersion();
    changed.clear();
    openRecent();
    if (QTest::currentTestFailed())
        return;
    QAction *clear = nullptr;
    for (auto *action : recent->actions()) {
        if (action->text() ==
            QCoreApplication::translate("MainMenuViewPrivate", "Clear Recent Projects"))
            clear = action;
    }
    QVERIFY(clear && clear->isEnabled());
    clickMenuRow(*bar, *recent, *clear);
    QVERIFY(documentWorkflowController->recentProjectFiles().isEmpty());
    QCOMPARE(changed.size(), 1);
    QCOMPARE(runtime.documentVersion(), opened);
    openRecent();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!clear->isEnabled());
    QVERIFY(!recent->actions().first()->isEnabled());
    AppOptions stored;
    QVERIFY(stored.general()->recentProjectFiles.isEmpty());
}

void ApplicationGuiTests::titleFilePopupOpensProjectsAndRemovesOnlyRecentEntries() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto firstPath = directory.filePath(QStringLiteral("First project.dspx"));
    const auto folder = QStringLiteral("Projects with long paths/Nested archive/Additional copies"
                                       "/Another long title to elide");
    QVERIFY(QDir(directory.path()).mkpath(folder));
    const auto secondPath = directory.filePath(folder + QStringLiteral("/Second project.dspx"));
    createDroppedProject(firstPath);
    createDroppedProject(secondPath);
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restoreSettings =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    QVERIFY(runtime.settings().clearRecentProjectFiles({}));
    QVERIFY(runtime.settings().addRecentProjectFile({}, firstPath));
    QVERIFY(runtime.settings().addRecentProjectFile({}, secondPath));
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto *combo = host.window->titleBar()->titleComboBox();
    QVERIFY(combo);
    auto *popup = combo->popupWindow();
    QVERIFY(popup);
    auto *content = popup->rootObject();
    QVERIFY(content);
    auto *selector = combo->rootObject();
    QVERIFY(selector);
    auto *mainWindow = host.window.get();
    QVERIFY(mainWindow);
    const auto cleanupPopup = qScopeGuard([&] { popup->close(); });
    const auto click = [](QWindow *window, QQuickItem *item) {
        QVERIFY(window && item && item->isVisible() && item->isEnabled());
        QCOMPARE(item->window(), window);
        const auto point = TestSupport::quickCenter(item);
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
    };
    const auto openPopup = [&] {
        if (popup->isVisible()) {
            click(mainWindow, selector);
            QTRY_VERIFY(!popup->isVisible());
        }
        host.window->requestActivate();
        QTRY_VERIFY(host.window->isActive());
        click(mainWindow, selector);
        QTRY_VERIFY(popup->isVisible() && popup->isExposed());
        QTRY_VERIFY(content->parentItem() && qFuzzyCompare(content->parentItem()->opacity(), 1.0));
        QCOMPARE(popup->transientParent(), mainWindow);
        QCOMPARE(content->window(), mainWindow);
        for (auto *surface : QGuiApplication::topLevelWindows())
            QVERIFY(!surface->isVisible() || surface->type() != Qt::Popup);
    };
    auto *list = content->findChild<QQuickItem *>("filePopupRecentList");
    QVERIFY(list);
    const auto recentItem = [list](const QString &path) -> QQuickItem * {
        for (auto *item : list->childItems()) {
            if (item->property("fullPath").toString() == path)
                return item;
        }
        return nullptr;
    };
    openPopup();
    if (QTest::currentTestFailed())
        return;
    const auto beforeOpen = runtime.documentVersion();
    QVERIFY(recentItem(firstPath));
    click(mainWindow, recentItem(firstPath)->findChild<QQuickItem *>("openRecentProject"));
    QTRY_COMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
                 QFileInfo(firstPath).canonicalFilePath());
    QVERIFY(runtime.documentVersion().documentId != beforeOpen.documentId);
    QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Dropped track"));
    const auto opened = runtime.documentVersion();
    const auto openedModel = TestSupport::projectSnapshot(*context->m_appModel);
    for (const auto &path : {firstPath, secondPath}) {
        openPopup();
        if (QTest::currentTestFailed())
            return;
        auto *item = recentItem(path);
        QVERIFY(item);
        QCOMPARE(item->property("current").toBool(), path == firstPath);
        auto *pathLabel = item->findChild<QQuickItem *>("filePopupRecentPath");
        QVERIFY(pathLabel);
        QCOMPARE(pathLabel->property("text").toString(), path);
        if (path == secondPath) {
            QVERIFY(pathLabel->implicitWidth() > pathLabel->width());
            QVERIFY(pathLabel->clip());
            QCOMPARE(pathLabel->property("elide").toInt(), int(Qt::ElideNone));
        }
        auto *more = item->findChild<QQuickItem *>("filePopupMoreButton");
        QVERIFY(more);
        click(mainWindow, more);
        auto *menu = content->findChild<QObject *>("filePopupMoreMenu");
        QVERIFY(menu);
        auto *remove = menu->findChild<QQuickItem *>("removeRecentProject");
        QVERIFY(remove);
        QQuickWindow *menuWindow = mainWindow;
        QTRY_VERIFY(menu->property("opened").toBool() && remove->isVisible() &&
                    remove->window() == mainWindow && mainWindow->isExposed());
        QCOMPARE(remove->isEnabled(), path != firstPath);
        if (remove->isEnabled()) {
            click(menuWindow, remove);
            QTRY_VERIFY(!recentItem(secondPath));
        } else {
            QTest::keyClick(menuWindow, Qt::Key_Escape);
            QTRY_COMPARE(mainWindow->activeFocusItem(), more);
        }
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(popup->isVisible());
        QCOMPARE(runtime.documentVersion(), opened);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), openedModel);
    }
    QCOMPARE(documentWorkflowController->recentProjectFiles(), QStringList{firstPath});
    QVERIFY(QFileInfo(secondPath).isFile());
    AppOptions stored;
    QCOMPARE(stored.general()->recentProjectFiles, QStringList{firstPath});
    click(mainWindow, selector);
    QTRY_VERIFY(host.window->isActive());
    auto *titleButton = selector->findChild<QQuickItem *>("projectTitleButton");
    QVERIFY(titleButton);
    titleButton->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(mainWindow, Qt::Key_Down);
    auto *newProject = content->findChild<QQuickItem *>("newProject");
    QVERIFY(newProject);
    QTRY_COMPARE(mainWindow->activeFocusItem(), newProject);
    QTest::keyClick(mainWindow, Qt::Key_Escape);
    QTRY_VERIFY(!popup->isVisible() && titleButton->hasActiveFocus());
    QTest::keyClick(mainWindow, Qt::Key_Down);
    QTRY_COMPARE(mainWindow->activeFocusItem(), newProject);
    QTest::keyClick(mainWindow, Qt::Key_Return);
    QTRY_VERIFY(runtime.documentVersion().documentId != opened.documentId &&
                !documentWorkflowController->busy());
    QVERIFY(documentWorkflowController->projectPath().isEmpty());
    QVERIFY(!historyManager->canUndo());
    const auto created = runtime.documentVersion();
    const auto createdModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto nativeDialogsDisabled = QGuiApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    bool sawPicker = false;
    TestSupport::FilePickerResponse dismiss([&](QQuickWindow &picker) {
        sawPicker = true;
        picker.close();
    });
    openPopup();
    if (QTest::currentTestFailed())
        return;
    click(mainWindow, content->findChild<QQuickItem *>("openProject"));
    QTRY_VERIFY(sawPicker);
    QCOMPARE(runtime.documentVersion(), created);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), createdModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::failedProjectOpenPreservesTheDocumentAndRecovers() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("damaged.dspx"));
    QFile damaged(path);
    QVERIFY(damaged.open(QIODevice::WriteOnly));
    const QByteArray contents = "{\"version\":\"1.0.0\",\"content\":";
    QCOMPARE(damaged.write(contents), contents.size());
    damaged.close();
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Unsaved edit survives failed open");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, track));
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undo = historyManager->nextUndoEntry();
    const auto oldPath = documentWorkflowController->projectPath();
    int savePrompts = 0;
    int errors = 0;
    TestSupport::ModalDialogResponse<MessageDialog> answer([&](MessageDialog &dialog) {
        auto *controls = QAccessible::queryAccessibleInterface(&dialog);
        const auto discard = MainWindow::tr("Don't save");
        if (TestSupport::visibleControl(controls, QAccessible::Button, discard)) {
            ++savePrompts;
            QVERIFY(TestSupport::clickDialogButton(dialog, discard));
            return;
        }
        ++errors;
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
        const auto heading = QCoreApplication::translate("DspxLoadSession", "Failed to open project");
        QCOMPARE(dialog.heading(), heading);
        QVERIFY(TestSupport::visibleControl(controls, QAccessible::StaticText, heading));
        QVERIFY(TestSupport::clickDialogButton(dialog, MainWindow::tr("OK")));
    });
    dropFiles(*host.window, {QUrl::fromLocalFile(path)});
    QTRY_VERIFY_WITH_TIMEOUT(errors == 1 && !documentWorkflowController->busy(), 10000);
    QCOMPARE(savePrompts, 1);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QCOMPARE(documentWorkflowController->projectPath(), oldPath);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QVERIFY(!historyManager->isOnSavePoint());
    QVERIFY(!documentWorkflowController->recentProjectFiles().contains(path));
    createDroppedProject(path);
    if (QTest::currentTestFailed())
        return;
    dropFiles(*host.window, {QUrl::fromLocalFile(path)});
    QTRY_VERIFY_WITH_TIMEOUT(!documentWorkflowController->busy(), 10000);
    QCOMPARE(errors, 1);
    QCOMPARE(savePrompts, 2);
    QVERIFY(runtime.documentVersion().documentId != before.documentId);
    QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Dropped track"));
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(path).canonicalFilePath());
    QVERIFY(historyManager->isOnSavePoint());
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::fileMenuOpensSavesAndExportsThroughThePicker() {
    QTemporaryDir directory(QDir::temp().filePath(QStringLiteral("project.v2-XXXXXX")));
    QVERIFY(directory.isValid());
    const auto sourcePath = directory.filePath(QStringLiteral("打开工程.dspx"));
    const auto savedPath = directory.filePath(QStringLiteral("保存工程.dspx"));
    createDroppedProject(sourcePath);
    if (QTest::currentTestFailed())
        return;
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    QTRY_VERIFY(!documentWorkflowController->busy());
    const auto nativeDialogsDisabled = QGuiApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    const auto chooseFile = [&](const char *action, MenuInput input,
                                const std::function<void(QQuickWindow &)> &respond,
                                const char *submenu = nullptr) {
        bool chosen = false;
        TestSupport::FilePickerResponse answer([&](QQuickWindow &picker) {
            respond(picker);
            chosen = true;
        });
        activateMainMenuAction(window, action, submenu, input);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY_WITH_TIMEOUT(chosen && !runtime.documentBusy(runtime.documentVersion().documentId), 10000);
    };
    const auto cancel = [](QQuickWindow &picker) { picker.close(); };
    const auto initial = runtime.documentVersion();
    chooseFile("&Open...", MenuInput::Action, cancel);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), initial);
    QVERIFY(documentWorkflowController->projectPath().isEmpty());
    chooseFile("&Open...", MenuInput::Pointer,
               [&](QQuickWindow &picker) { TestSupport::enterFilePath(picker, sourcePath); });
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(sourcePath).canonicalFilePath());
    QVERIFY(runtime.documentVersion().documentId != initial.documentId);
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    auto *track = context->m_appModel->tracks().first();
    QCOMPARE(track->name(), QStringLiteral("Dropped track"));
    QVERIFY(historyManager->isOnSavePoint());
    QVERIFY(documentWorkflowController->recentProjectFiles().contains(
        documentWorkflowController->projectPath()));
    const auto document = runtime.documentVersion().documentId;
    QVERIFY(runtime.project().renameTrack(commandContext(), Automation::TrackId(track->id()),
                                          QStringLiteral("Saved from the menu")));
    const auto *edit = historyManager->nextUndoEntry();
    QVERIFY(edit);
    chooseFile("Save &as...", MenuInput::Action, cancel);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!QFileInfo::exists(savedPath));
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(sourcePath).canonicalFilePath());
    QCOMPARE(historyManager->nextUndoEntry(), edit);
    QVERIFY(!historyManager->isOnSavePoint());
    chooseFile("Save &as...", MenuInput::Pointer, [&](QQuickWindow &picker) {
        const auto enterName = [&](const QString &name) {
            QQuickItem *field = nullptr;
            QTRY_VERIFY((field = TestSupport::findQuickItem(picker.contentItem(), [](QQuickItem *item) {
                return item->isVisible() && item->objectName() == QStringLiteral("fileNameTextField");
            })));
            QTest::mouseClick(&picker, Qt::LeftButton, {}, TestSupport::quickCenter(field));
            QVERIFY(field->hasActiveFocus());
            QGuiApplication::clipboard()->setText(name);
            QTest::keySequence(&picker, QKeySequence::SelectAll);
            QTest::keySequence(&picker, QKeySequence::Paste);
        };
        enterName(QDir::toNativeSeparators(sourcePath));
        TestSupport::clickPickerButton(picker, QCoreApplication::translate("QPlatformTheme", "Save"));
        TestSupport::clickPickerButton(picker, QCoreApplication::translate("QPlatformTheme", "&No"));
        enterName(QFileInfo(savedPath).completeBaseName());
        QTest::keyClick(&picker, Qt::Key_Return);
    });
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QFileInfo(savedPath).isFile());
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(savedPath).canonicalFilePath());
    QCOMPARE(runtime.documentVersion().documentId, document);
    QVERIFY(historyManager->isOnSavePoint());
    QCOMPARE(historyManager->nextUndoEntry(), edit);
    QVERIFY(documentWorkflowController->recentProjectFiles().contains(
        documentWorkflowController->projectPath()));
    typeTrackName(window, QStringLiteral("Saved again"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(track->name(), QStringLiteral("Saved from the menu"));
    QTest::keySequence(&window, QKeySequence::Save);
    QTRY_COMPARE(track->name(), QStringLiteral("Saved again"));
    QTRY_VERIFY(historyManager->isOnSavePoint());
    QVERIFY(!QGuiApplication::modalWindow());

    auto *buttons = window.titleBar()->actionButtonsView();
    QVERIFY(buttons && buttons->rootObject());
    auto *toolbar = buttons->rootObject();
    auto *save = toolbar->findChild<QQuickItem *>("btnSave");
    auto *undo = toolbar->findChild<QQuickItem *>("btnUndo");
    auto *redo = toolbar->findChild<QQuickItem *>("btnRedo");
    QVERIFY(save && undo && redo);
    const auto originalTempo = context->m_appModel->timeline().tempoAt(0);
    const auto editedTempo = originalTempo + 12.5;
    QVERIFY(runtime.timeline().setTempo(commandContext(), 0, editedTempo));
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(undo));
    QCOMPARE(context->m_appModel->timeline().tempoAt(0), originalTempo);
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(redo));
    QCOMPARE(context->m_appModel->timeline().tempoAt(0), editedTempo);
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(save));
    QTRY_VERIFY(historyManager->isOnSavePoint());
    QVERIFY(!QGuiApplication::modalWindow());

    DspxProjectConverter converter;
    AppModel loaded;
    QString error;
    QVERIFY2(converter.load(savedPath, &loaded, error, ImportMode::NewProject), qPrintable(error));
    QCOMPARE(loaded.tracks().size(), 1);
    QCOMPARE(loaded.tracks().first()->name(), QStringLiteral("Saved again"));
    QCOMPARE(loaded.timeline().tempoAt(0), editedTempo);
    AppModel original;
    QVERIFY2(converter.load(sourcePath, &original, error, ImportMode::NewProject),
             qPrintable(error));
    QCOMPARE(original.tracks().first()->name(), QStringLiteral("Dropped track"));
    QCOMPARE(runtime.documentVersion().documentId, document);

    const auto beforeExport = runtime.documentVersion();
    const auto modelBeforeExport = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undoBeforeExport = historyManager->nextUndoEntry();
    const auto midiPath = directory.filePath(QStringLiteral("导出.mid"));
    chooseFile("MIDI file...", MenuInput::Action, cancel, "Export");
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!QFileInfo::exists(midiPath));
    chooseFile("MIDI file...", MenuInput::Pointer, [&](QQuickWindow &picker) {
        TestSupport::enterFilePath(picker, QFileInfo(midiPath).completeBaseName());
    }, "Export");
    if (QTest::currentTestFailed())
        return;
    const auto midi = MidiFileParser::parse(midiPath);
    QVERIFY2(midi.valid, qPrintable(midi.errorMessage));
    size_t noteCount = 0;
    for (const auto &midiTrack : midi.mediate.tracks()) {
        for (const auto &note : midiTrack.notes) {
            ++noteCount;
            QCOMPARE(note.key, 64);
            QCOMPARE(note.length, 480);
        }
    }
    QCOMPARE(noteCount, size_t{1});
    for (const bool advanced : {false, true}) {
        bool opened = false;
        TestSupport::ModalDialogResponse<AudioExportDialog> response([&](AudioExportDialog &dialog) {
            QCOMPARE(dialog.advanced(), advanced);
            QCOMPARE(dialog.transientParent(), &window);
            opened = true;
            dialog.reject();
        });
        activateMainMenuAction(window, advanced ? "Audio file (advanced export)..." : "Audio file...",
                               "Export", MenuInput::Action);
        QTRY_VERIFY(opened);
    }
    QCOMPARE(runtime.documentVersion(), beforeExport);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), modelBeforeExport);
    QCOMPARE(historyManager->nextUndoEntry(), undoBeforeExport);
    QVERIFY(historyManager->isOnSavePoint());
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(savedPath).canonicalFilePath());
}

void ApplicationGuiTests::projectDropCanCancelThenOpenTheDocument() {
    using AppOptionsGlobal::ProjectWindowMode;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("拖入工程.dspx"));
    createDroppedProject(path);
    if (QTest::currentTestFailed())
        return;
    const auto additional = directory.filePath(QStringLiteral("additional.dspx"));
    QVERIFY(QFile::copy(path, additional));
    const QScopedValueRollback preference(appOptions->general()->projectWindowMode);
    DocumentWindowManager windows(*context);
    auto &host = windows.createDocument();
    auto &other = windows.createDocument();
    const auto otherPath = directory.filePath(QStringLiteral("other.dspx"));
    auto &otherRuntime = *other.context->m_coreRuntime;
    {
        const SingletonRegistry::Scope scope(other.context->services());
        QVERIFY(otherRuntime.documents().saveDocument({.expected = otherRuntime.documentVersion()},
                                                     otherPath));
    }
    const auto otherVersion = otherRuntime.documentVersion();
    QVERIFY(QMetaObject::invokeMethod(host.window.get(), "detachBottomPanel"));
    auto *detached = host.window->detachedPanelWindow();
    QVERIFY(detached);
    QVERIFY(host.window->setEditorPanelVisibility(true, true));
    auto &runtime = *context->m_coreRuntime;
    Automation::TrackDraftDto unsaved;
    unsaved.name = QStringLiteral("Unsaved track");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, unsaved));
    QVERIFY(!historyManager->isOnSavePoint());
    const auto before = runtime.documentVersion();
    const auto *undo = historyManager->nextUndoEntry();
    for (bool discard : {false, true}) {
        QWindow *receiver = detached;
        QPoint dropPosition(20, 20);
        if (discard) {
            auto *tracks = host.window->tracks()->canvas();
            QVERIFY(tracks);
            auto *item = tracks;
            receiver = tracks->window();
            QVERIFY(receiver && item && item->isVisible());
            dropPosition = TestSupport::quickCenter(item);
        }
        const auto mode = discard ? ProjectWindowMode::NewWindow : ProjectWindowMode::Ask;
        appOptions->general()->projectWindowMode = mode;
        bool answered = false;
        TestSupport::ModalDialogResponse<MessageDialog> answer([&](MessageDialog &dialog) {
            QCOMPARE(dialog.transientParent(), receiver);
            QVERIFY(TestSupport::visibleControl(QAccessible::queryAccessibleInterface(&dialog),
                                                QAccessible::Button,
                                                MainWindow::tr("Don't save")));
            const auto text = discard ? MainWindow::tr("Don't save") : MainWindow::tr("Cancel");
            answered = TestSupport::clickDialogButton(dialog, text);
        });
        QList<QUrl> urls{QUrl::fromLocalFile(path)};
        if (discard) {
            urls.prepend(QUrl::fromLocalFile(otherPath));
            urls.append(QUrl::fromLocalFile(additional));
            urls.append(QUrl::fromLocalFile(path));
        }
        dropFiles(*receiver, urls, dropPosition);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(answered && !documentWorkflowController->busy());
        QCOMPARE(otherRuntime.documentVersion(), otherVersion);
        QCOMPARE(appOptions->general()->projectWindowMode, mode);
        if (!discard) {
            QCOMPARE(windows.documents().size(), 2U);
            QCOMPARE(runtime.documentVersion(), before);
            QCOMPARE(historyManager->nextUndoEntry(), undo);
            QCOMPARE(context->m_appModel->tracks().first()->name(), unsaved.name);
            continue;
        }
        QVERIFY(runtime.documentVersion().documentId != before.documentId);
        QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
                 QFileInfo(path).canonicalFilePath());
        const auto *extra = windows.findPath(additional);
        QVERIFY(extra);
        QTRY_COMPARE(extra->context->m_coreRuntime->documentPath(), additional);
        QCOMPARE(windows.documents().size(), 3U);
        QCOMPARE(context->m_appModel->tracks().size(), 1);
        QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Dropped track"));
        auto *list = host.window->tracks()->trackList();
        QVERIFY(list);
        QTRY_COMPARE(list->trackCount(), 1);
        auto *control = list->trackAt(0);
        QVERIFY(control);
        QCOMPARE(control->name(), QStringLiteral("Dropped track"));
        QTRY_VERIFY(host.window->title().contains(QFileInfo(path).completeBaseName()));
        QVERIFY(historyManager->isOnSavePoint());
        QVERIFY(!historyManager->canUndo());
    }
}

void ApplicationGuiTests::mixedFileDropRejectsAtomicallyAndAllowsTheNextImport() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto projectPath = directory.filePath(QStringLiteral("project.dspx"));
    const auto audioPath = directory.filePath(QStringLiteral("导入.wav"));
    createDroppedProject(projectPath);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(TestSupport::writeWave(audioPath, QVector<float>(4800, 0.2f)));
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.playback().setPosition(commandContext(), 7200));
    const auto releaseAudio = qScopeGuard([&] {
        const auto reset = runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
        QVERIFY(reset);
        QTRY_VERIFY(taskManager->tasks().isEmpty());
    });
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto tracksBefore = context->m_appModel->tracks();
    QMimeData unsupported;
    unsupported.setUrls({QUrl(QStringLiteral("https://example.invalid/project.dspx")),
                         QUrl::fromLocalFile(directory.filePath(QStringLiteral("notes.txt")))});
    QDragEnterEvent rejected(QPoint(20, 20), Qt::CopyAction, &unsupported, Qt::LeftButton,
                             Qt::NoModifier);
    QGuiApplication::sendEvent(host.window.get(), &rejected);
    QVERIFY(!rejected.isAccepted());

    bool errorShown = false;
    TestSupport::ModalDialogResponse<MessageDialog> acknowledge([&](MessageDialog &dialog) {
        const auto title = DocumentImportController::tr("Import");
        const auto message = DocumentImportController::tr(
            "A project file cannot be imported together with other files.");
        QCOMPARE(dialog.title(), title);
        QCOMPARE(dialog.heading(), title);
        QCOMPARE(dialog.message(), message);
        QCOMPARE(dialog.modality(), Qt::WindowModal);
        QCOMPARE(dialog.transientParent(), host.window.get());
        errorShown = TestSupport::clickDialogButton(dialog, DocumentImportController::tr("Close"));
    });
    dropFiles(*host.window, {QUrl::fromLocalFile(projectPath), QUrl::fromLocalFile(audioPath)});
    QVERIFY(!errorShown);
    QTRY_VERIFY(errorShown);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(context->m_appModel->tracks(), tracksBefore);
    QVERIFY(!historyManager->canUndo());

    dropFiles(*host.window, {QUrl::fromLocalFile(audioPath)});
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(context->m_appModel->tracks().size(), tracksBefore.size() + 1);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto *importedTrack = context->m_appModel->tracks().last();
    QCOMPARE(importedTrack->clips().count(), 1);
    const auto *audio = dynamic_cast<const AudioClip *>(*importedTrack->clips().begin());
    QVERIFY(audio);
    QCOMPARE(QFileInfo(audio->path()).canonicalFilePath(),
             QFileInfo(audioPath).canonicalFilePath());
    QCOMPARE(audio->start() + audio->clipStart(), 7200);
    QCOMPARE(audio->audioInfo().frames, 4800);
    QCOMPARE(audio->playLengthMs(), 100.0);
    auto *list = host.window->tracks()->trackList();
    QVERIFY(list);
    QTRY_COMPARE(list->trackCount(), tracksBefore.size() + 1);
    auto *control = list->trackAt(list->trackCount() - 1);
    QVERIFY(control);
    QCOMPARE(control->name(), QFileInfo(audioPath).baseName());
    QVERIFY(runtime.documentVersion().revision > before.revision);
    historyManager->undo();
    QCOMPARE(context->m_appModel->tracks(), tracksBefore);
    QTRY_COMPARE(list->trackCount(), tracksBefore.size());
    QVERIFY(!historyManager->canUndo());
}
