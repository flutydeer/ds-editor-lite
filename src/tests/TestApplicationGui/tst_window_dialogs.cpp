#include "tst_application_gui.h"
#include "MainWindowInputs.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/PanelControls.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/PackageManager/PackageManagerDialog.h"
#include "UI/Dialogs/Help/AboutDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "Controller/EditorViewController.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/ActionButtonsView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/MainWindow.h"
#include "UI/Utils/QuickMenu.h"

#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QGuiApplication>
#include <QAction>
#include <QCloseEvent>
#include <QFile>
#include <QFileInfo>
#include <QClipboard>
#include <QCursor>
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
#include <QWindow>
#include <QtTest/QTest>

using TestSupport::MainWindowFixture;
using TestSupport::activateMainMenuAction;
using TestSupport::clickPanelButton;
using TestSupport::typeTrackName;

void ApplicationGuiTests::cancelingMainWindowClosePreservesTheEditableDocument_data() {
    QTest::addColumn<bool>("cancelSavePicker");
    QTest::newRow("cancel-save-decision") << false;
    QTest::newRow("cancel-save-picker") << true;
}

void ApplicationGuiTests::cancelingMainWindowClosePreservesTheEditableDocument() {
    QFETCH(bool, cancelSavePicker);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    auto *track = context->m_appModel->tracks().first();
    const auto renamed = QStringLiteral("Unsaved close decision");
    auto version = runtime.documentVersion();
    typeTrackName(*host.window, renamed);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(historyManager->isOnSavePoint());
    QCOMPARE(runtime.documentVersion(), version);
    auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const ActionSequence *undo = nullptr;
    QSignalSpy approved(documentWorkflowController,
                        &DocumentWorkflowController::terminationApproved);
    const auto nativeDialogsDisabled = QGuiApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    const auto restoreDialogs = qScopeGuard(
        [&] { QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    bool answered = false;
    bool pickerCanceled = false;
    TestSupport::ModalDialogResponse<MessageDialog> answer([&](MessageDialog &dialog) {
        QVERIFY(!answered);
        QCOMPARE(track->name(), renamed);
        QCOMPARE(runtime.documentVersion().revision, version.revision + 1);
        version = runtime.documentVersion();
        before = TestSupport::projectSnapshot(*context->m_appModel);
        undo = historyManager->nextUndoEntry();
        QVERIFY(undo);
        QVERIFY(TestSupport::visibleControl(QAccessible::queryAccessibleInterface(&dialog),
                                            QAccessible::Button, MainWindow::tr("Don't save")));
        const auto label = cancelSavePicker ? MainWindow::tr("Save") : MainWindow::tr("Cancel");
        answered = true;
        QVERIFY(TestSupport::clickDialogButton(dialog, label));
    });
    TestSupport::FilePickerResponse cancelPicker([&](QQuickWindow &picker) {
        QVERIFY(cancelSavePicker && answered);
        pickerCanceled = true;
        TestSupport::clickPickerButton(picker, QCoreApplication::translate("QPlatformTheme", "Cancel"));
    });
    QVERIFY(!host.window->close());
    QTRY_VERIFY(answered && (!cancelSavePicker || pickerCanceled) &&
                !documentWorkflowController->busy());
    QVERIFY(approved.isEmpty());
    QVERIFY(host.window->isVisible());
    QVERIFY(host.window->title().startsWith(QStringLiteral("● ")));
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QVERIFY(!historyManager->isOnSavePoint());
    QVERIFY(documentWorkflowController->projectPath().isEmpty());
    QVERIFY(runtime.project().renameTrack(commandContext(), Automation::TrackId(track->id()),
                                          QStringLiteral("Editing continued")));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
}

void ApplicationGuiTests::closingTheMainWindowReleasesTheDefaultDialogParent() {
    QPointer<QuickFormDialog> ownedDialog;
    {
        MainWindow window;
        ownedDialog = new QuickFormDialog;
        connect(ownedDialog, &QuickDialogWindow::closed, ownedDialog, &QObject::deleteLater);
        QCOMPARE(ownedDialog->transientParent(), &window);
        ownedDialog->resize(320, 120);
        ownedDialog->show();
        QVERIFY(ownedDialog->isVisible());
    }
    QTRY_VERIFY(ownedDialog.isNull());
    QuickFormDialog independent;
    QVERIFY(!independent.transientParent());
    independent.resize(320, 120);
    independent.show();
    QTRY_VERIFY(independent.isVisible());
}

void ApplicationGuiTests::detachedMenuSaveActionsReachDocumentWorkflow() {
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    // Only the primary menu exists before the panel is detached.
    auto *primaryMenu = window.menuView();
    QVERIFY(primaryMenu);
    auto *bottom = window.editor();
    QVERIFY(bottom);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());
    auto *secondaryMenu = detached->menuView();
    QVERIFY(secondaryMenu && secondaryMenu != primaryMenu);

    const auto nativeDisabled = QGuiApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard(
        [&] { QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled); });
    for (auto *menu : {primaryMenu, secondaryMenu}) {
        for (auto *action : {menu->actionSave(), menu->actionSaveAs()}) {
            QPointer<QWindow> origin;
            TestSupport::FilePickerResponse cancel([&](QQuickWindow &picker) {
                origin = picker.transientParent();
                picker.close();
            });
            action->trigger();
            QTRY_COMPARE(origin.data(), menu == primaryMenu ? static_cast<QWindow *>(&window)
                                                            : static_cast<QWindow *>(detached));
            QTRY_VERIFY(!documentWorkflowController->busy());
        }
    }
}

void ApplicationGuiTests::detachedMenuGlobalDialogsBlockAllProjects() {
    const QScopedValueRollback detachEnabled(appOptions->developer()->enablePanelDetach, true);
    DocumentWindowManager projects(*context);
    auto &other = *projects.createDocument().window;
    auto &document = projects.createDocument();
    const SingletonRegistry::Scope scope(document.context->services());
    auto &window = *document.window;
    window.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    QVERIFY(window.setEditorPanelVisibility(true, true));
    auto *bottom = window.editor();
    QVERIFY(bottom);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());
    auto *menu = detached->menuView();
    QVERIFY(menu);

    for (const auto *label : {"General", "Manage packages", "About..."}) {
        auto *action = TestSupport::findMainMenuCommand(*menu, QString::fromLatin1(label));
        QVERIFY2(action, label);
        action->trigger();
        QPointer<QWindow> modal;
        QTRY_VERIFY((modal = QGuiApplication::modalWindow()));
        QCOMPARE(modal->transientParent(), detached);
        QCOMPARE(modal->modality(), Qt::ApplicationModal);
        QCOMPARE(WindowDialogs::blockingWindow(window), modal.data());
        QCOMPARE(WindowDialogs::blockingWindow(other), modal.data());
        if (QLatin1StringView(label) == "About...") {
            auto *about = qobject_cast<AboutDialog *>(modal.data());
            QVERIFY(about);
            QCOMPARE(about->title(), QCoreApplication::translate("Application", "About %1")
                                         .arg(QCoreApplication::applicationName()));
            auto *description =
                about->bodyItem()->findChild<QQuickItem *>(QStringLiteral("aboutDescription"));
            QVERIFY(description);
            QTRY_VERIFY(description->hasActiveFocus());
            QTest::keyClick(about, Qt::Key_Tab);
            QCOMPARE(description->property("selectedText").toString(),
                     QStringLiteral("apache.org/licenses"));
            TestSupport::clickTextEditAction(
                *description, QCoreApplication::translate("QLineEdit", "&Copy").remove(u'&'));
            QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("apache.org/licenses"));
            QVERIFY(TestSupport::clickDialogButton(*about, AboutDialog::tr("OK")));
        } else if (QLatin1StringView(label) == "Manage packages") {
            auto *packages = qobject_cast<PackageManagerDialog *>(modal.data());
            QVERIFY(packages);
            QTest::keyClick(packages, Qt::Key_Escape);
        } else {
            modal->close();
        }
        QTRY_VERIFY(modal.isNull());
        QVERIFY(!WindowDialogs::blockingWindow(other));
    }
}

void ApplicationGuiTests::standaloneOptionsDialogBlocksBackgroundInteraction() {
    auto &runtime = *context->m_coreRuntime;
    const auto options = runtime.settings().getSettings();
    QVERIFY(options);
    const auto restoreOptions =
        qScopeGuard([&] { runtime.settings().updateAppearance({}, options.get().appearance); });
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    const auto noteId = insertSelectedNote();
    QVERIFY(noteId >= 0);
    auto &window = *host.window;
    auto *bottom = window.editor();
    auto *workspace = &window;
    auto *piano = bottom ? bottom->clipEditorView()->pianoRollView()->canvas() : nullptr;
    QVERIFY(bottom && workspace && piano);
    bottom->clipEditorView()->onActiveClipChanged(singingClip->id());
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    auto *canvas = piano;
    QCOMPARE(canvas->window(), workspace);
    QTRY_VERIFY(canvas->hasActiveFocus());
    const auto *note = singingClip->findNoteById(noteId);
    QVERIFY(note);
    QVERIFY(window.centerPianoRollAt(
        singingClip->start() + note->localStart() + note->length() * 0.5, note->keyIndex()));
    auto *menu = window.menuView();
    QVERIFY(menu);
    QAction *undo = nullptr;
    for (auto *entry : menu->actions()) {
        if (auto *submenu = QuickMenu::fromAction(entry)) {
            for (auto *action : submenu->actions()) {
                if (action->shortcut() == QKeySequence("Ctrl+Z"))
                    undo = action;
            }
        }
    }
    QVERIFY(undo);
    QVERIFY(undo->isEnabled());
    QSignalSpy undoRequested(undo, &QAction::triggered);
    const auto before = runtime.documentVersion();
    const auto *historyEntry = historyManager->nextUndoEntry();
    QVERIFY(historyEntry);
    activateMainMenuAction(window, "A&ppearance...");
    QPointer<AppOptionsDialog> panel;
    QTRY_VERIFY((panel = qobject_cast<AppOptionsDialog *>(QGuiApplication::modalWindow())));
    auto *animation = TestSupport::settingsItem(panel->bodyItem(),
                                                QStringLiteral("appearanceAnimationEnabled"));
    QVERIFY(animation);
    TestSupport::clickSetting(*panel, animation);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(appOptions->appearance()->animationEnabled, !options.get().appearance.animationEnabled);
    QTest::keySequence(panel, undo->shortcut());
    QVERIFY(undoRequested.isEmpty());
    QVERIFY(singingClip->findNoteById(noteId));
    QTest::keyClick(panel, Qt::Key_Escape);
    QTRY_VERIFY(panel.isNull());
    // Offscreen has no window manager to reactivate the owner after a modal closes.
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        window.requestActivate();
    QTRY_VERIFY(canvas->hasActiveFocus());
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), historyEntry);
    // A shortcut first reveals a history target outside the viewport.
    const auto &focus = historyEntry->focusTransition();
    QVERIFY(focus);
    QTRY_COMPARE(window.focusVisibility(focus->after), HistoryFocusVisibility::Visible);
    QTest::keySequence(&window, undo->shortcut());
    QCOMPARE(undoRequested.count(), 1);
    QVERIFY(!singingClip->findNoteById(noteId));
}
