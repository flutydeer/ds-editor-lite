#include "tst_native_desktop.h"
#include "../TestSupport/WindowDialogs.h"
#include "../TestSupport/PanelControls.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/FixtureAudioDriver.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/VoicebankFixture.h"
#ifdef Q_OS_MACOS
#  include "MacApplicationMenu.h"
#endif

#include "Automation/CoreRuntime.h"
#include "Automation/Public/PublicAutomationRegistry.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Bootstrap/WindowPlacement.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/MainWindow.h"
#include "UI/Window/DocumentWindowManager.h"
#include "Controller/TrackController.h"
#include "Controller/PlaybackController.h"
#include "Modules/Audio/AudioContext.h"
#include "Modules/Audio/TrackInferenceHandler.h"
#include "Modules/Import/DocumentImportController.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/ClipboardDataModel/DecodedClipboardPayload.h"
#include "Global/ControllerGlobal.h"
#include "Modules/ProjectConverters/DspxProjectConverterUi.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QMimeData>
#include <QJsonDocument>
#include "UI/Utils/QuickMenu.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/ComboBox.h>
#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/Tasking/Task.h>
#include <TalcsDevice/AudioDriverManager.h>
#include <TalcsCore/AudioSourceClipSeries.h>
#include <TalcsDspx/DspxTrackContext.h>

#include <QPointer>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWidget>
#include <QWindow>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QtTest/QTest>
#include <algorithm>

namespace {
    bool selectFixtureAudioOutput() {
        auto *output = AudioSystem::outputSystem()->outputContext();
        auto driver = std::make_unique<TestSupport::FixtureAudioDriver>(true);
        const auto name = driver->name();
        if (!output->driverManager()->addAudioDriver(driver.get()))
            return false;
        driver.release(); // The driver manager owns registered drivers.
        return output->setDriver(name);
    }

    bool clickDialogButton(const QString &text) {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return false;
        for (auto *button : dialog->findChildren<Button *>()) {
            if (button->text() == text) {
                button->click();
                return true;
            }
        }
        dialog->reject();
        return false;
    }

    QAction *fileMenuAction(MainMenuView &bar, const char *label) {
        const auto text = QCoreApplication::translate("MainMenuViewPrivate", label);
        for (auto *top : bar.topLevelMenuActions()) {
            auto *menu = QuickMenu::fromAction(top);
            if (!menu || !menu->actions().contains(bar.actionNew()))
                continue;
            for (auto *action : menu->actions()) {
                if (action->text() == text)
                    return action;
            }
        }
        return nullptr;
    }

    void triggerFileCommand(MainMenuView &bar, const char *label, char key) {
        auto *action = fileMenuAction(bar, label);
        QVERIFY(action && action->isEnabled());
#ifdef Q_OS_MACOS
        QTRY_VERIFY(MacApplicationMenu::isCurrent(bar));
        QVERIFY(MacApplicationMenu::triggerCommand(key));
#else
        Q_UNUSED(key);
        action->trigger();
#endif
    }

    void dockReopen(DocumentWindowManager &windows) {
#ifdef Q_OS_MACOS
        MacApplicationMenu::reopen(windows.active() != nullptr);
#else
        windows.activateApplication();
#endif
    }

    void openFromWindowlessMenu(MainMenuView &menu, DocumentWindowManager &windows,
                                const QString &path) {
        packageManager->initialize({TestSupport::voicebankRoot()});
        QTRY_COMPARE(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
        const auto nativeDialogs = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard(
            [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogs); });
        for (const bool accept : {false, true}) {
            bool answered = false;
            QTimer response;
            QObject::connect(&response, &QTimer::timeout, &menu, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                response.stop();
                const auto dismiss = qScopeGuard([&] {
                    if (dialog->isVisible())
                        dialog->reject();
                });
                auto *picker = qobject_cast<QFileDialog *>(dialog);
                QVERIFY(picker);
                QVERIFY(!picker->parentWidget());
                dockReopen(windows);
                QVERIFY(!windows.active());
                if (accept) {
                    auto *name = picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
                    auto *buttons = picker->findChild<QDialogButtonBox *>();
                    QVERIFY(name && buttons);
                    QTest::mouseClick(name, Qt::LeftButton);
                    name->selectAll();
                    name->insert(QDir::toNativeSeparators(path));
                    QCOMPARE(picker->selectedFiles(), QStringList{path});
                    auto *open = buttons->button(QDialogButtonBox::Open);
                    QVERIFY(open && open->isEnabled());
                    QTest::mouseClick(open, Qt::LeftButton);
                } else {
                    picker->reject();
                }
                answered = true;
            });
            response.start(10);
            triggerFileCommand(menu, "&Open...", 'o');
            QTRY_VERIFY(answered);
            if (accept) {
                QTRY_VERIFY(windows.findPath(path));
                auto *opened = windows.findPath(path);
                QTRY_COMPARE(opened->context->m_coreRuntime->documentPath(), path);
            } else {
                // Returning focus after dismissing a picker is an ordinary activation.
                emit qApp->applicationStateChanged(Qt::ApplicationActive);
                QVERIFY(!windows.active());
            }
        }
    }

    class PendingExitTask final : public Task {
    public:
        QSemaphore entered;
        QSemaphore release;

    protected:
        void runTask() override {
            entered.release();
            release.acquire();
        }
    };
}

void NativeDesktopTests::closingMainWindowWaitsForBackgroundTasks_data() {
    QTest::addColumn<bool>("restart");
    QTest::newRow("exit") << false;
    QTest::newRow("restart") << true;
}

void NativeDesktopTests::closingMainWindowWaitsForBackgroundTasks() {
    QFETCH(bool, restart);
    if (!qEnvironmentVariableIsSet("DSEL_TEST_GUI_LIFECYCLE")) {
        runIsolatedDesktopCase();
        return;
    }
    GuiAppFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    appOptions->appearance()->useNativeFrame = true;
    appOptions->developer()->enablePanelDetach = true;
    MainWindow window;
    TestSupport::placeWindowOnScreen(window, {1100, 800});
    window.show();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto interaction = beginIsolatedDesktopInteraction();
    auto &runtime = *fixture.context->m_coreRuntime;
    QVERIFY(runtime.project().renameTrack(
        {.expected = runtime.documentVersion(), .source = Automation::InvocationSource::Test},
        Automation::TrackId(fixture.context->m_appModel->tracks().first()->id()),
        QStringLiteral("Unsaved at exit")));
    const auto version = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    QVERIFY(!historyManager->isOnSavePoint());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    TestSupport::clickPanelButton(*bottom, "btnPanelDetach");
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());

    PendingExitTask pending;
    connect(&pending, &Task::finished, &window, [&] { taskManager->removeTask(&pending); });
    const auto releaseOnExit = qScopeGuard([&] {
        pending.release.release();
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::processEvents();
        auto *thread = taskManager->thread();
        if (thread != qApp->thread()) {
            QMetaObject::invokeMethod(
                taskManager, [] { taskManager->moveToThread(qApp->thread()); },
                Qt::BlockingQueuedConnection);
            thread->quit();
            QVERIFY(thread->wait(3000));
            delete thread;
        }
    });
    taskManager->addAndStartTask(&pending);
    QTRY_COMPARE(pending.entered.available(), 1);
    QSignalSpy approved(documentWorkflowController,
                        &DocumentWorkflowController::terminationApproved);
    QSignalSpy completed(taskManager, &TaskManager::allDone);
    bool discarded = false;
    QTimer answer;
    answer.setInterval(10);
    connect(&answer, &QTimer::timeout, &window, [&] {
        QPointer<QDialog> prompt = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!prompt || qobject_cast<RestartDialog *>(prompt.data()))
            return;
        answer.stop();
        const auto dismissOnFailure = qScopeGuard([&] {
            if (prompt && !discarded)
                prompt->reject();
        });
        Button *discard = nullptr;
        for (auto *button : prompt->findChildren<Button *>()) {
            if (button->text() == MainWindow::tr("Don't save"))
                discard = button;
        }
        QVERIFY(discard);
        discarded = true;
        QTest::mouseClick(discard, Qt::LeftButton);
    });
    answer.start();
    if (restart) {
        RestartDialog prompt(QStringLiteral("Apply changed settings"), true, &window);
        prompt.show();
        QTRY_VERIFY(prompt.isVisible());
        Button *now = nullptr;
        for (auto *button : prompt.findChildren<Button *>()) {
            if (button->text() == RestartDialog::tr("Restart Now"))
                now = button;
        }
        QVERIFY(now);
        QTest::mouseClick(now, Qt::LeftButton);
    } else {
        QVERIFY(!window.close());
    }
    QTRY_VERIFY(discarded && pending.terminated());
    QCOMPARE(approved.count(), 1);
    QCOMPARE(approved.first().first().value<TerminationMode>(),
             restart ? TerminationMode::Restart : TerminationMode::Exit);
    QVERIFY(window.isVisible());
    QVERIFY(!detached->isVisible());
    QVERIFY(completed.isEmpty());
    QVERIFY(!pending.stopped());
    QVERIFY(!qApp->property("restart").toBool());
    QPointer<TaskDialog> progress;
    QTRY_VERIFY((progress = TestSupport::visibleDialogForWindow<TaskDialog>(window)));
    QVERIFY(!window.close());
    QCOMPARE(approved.count(), 1);
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);

    pending.release.release();
    QTRY_VERIFY(pending.stopped() && !completed.isEmpty());
    QTRY_VERIFY(!window.isVisible() && (!progress || !progress->isVisible()));
    QCOMPARE(qApp->property("restart").toBool(), restart);
    QVERIFY(taskManager->tasks().isEmpty());
}

void NativeDesktopTests::closingLastProjectWindowFollowsPlatformBehavior_data() {
    QTest::addColumn<bool>("dirty");
    QTest::addColumn<bool>("keepRunning");
    QTest::newRow("quit-blank") << false << false;
    QTest::newRow("quit-cancel-then-discard") << true << false;
    QTest::newRow("windowless-blank") << false << true;
    QTest::newRow("windowless-cancel-then-discard") << true << true;
}

void NativeDesktopTests::closingLastProjectWindowFollowsPlatformBehavior() {
    QFETCH(bool, keepRunning);
    if (!qEnvironmentVariableIsSet("DSEL_TEST_GUI_LIFECYCLE")) {
        // Windowless cases open more documents after closing the last window.
        // The child enforces a separate deadline for application shutdown.
        runIsolatedDesktopCase(std::chrono::seconds(keepRunning ? 45 : 20));
        return;
    }
    GuiAppFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    appOptions->appearance()->useNativeFrame = false;
    appOptions->developer()->enablePanelDetach = true;
    using Behavior = DocumentWindowManager::LastWindowBehavior;
    DocumentWindowManager windows(*fixture.context,
                                  keepRunning ? Behavior::KeepRunning : Behavior::Quit);
    auto &last = windows.createDocument();
    auto &first = windows.createDocument();
    const auto firstId = first.context->m_coreRuntime->documentVersion().documentId;
    const auto kept = last.context->m_coreRuntime->documentVersion();
    QPointer<MainWindow> importingWindow = first.window.get();
    {
        const SingletonRegistry::Scope scope(first.context->services());
        Automation::PublicAutomationHostServices host;
        windows.configureAutomation(host);
        bool checked = false;
        QTimer::singleShot(0, this, [&] {
            auto *input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            QVERIFY(input);
            const auto dismiss = qScopeGuard([&] { input->reject(); });
            const auto closed = host.closeDocument(*first.context->m_coreRuntime, true);
            QVERIFY(!closed);
            QCOMPARE(closed.getError().code, Automation::AutomationErrorCode::Busy);
            QCOMPARE(windows.terminate(TerminationMode::Restart, TerminationSavePolicy::Discard),
                     TerminationRequestResult::Busy);
            QVERIFY(!last.context->m_coreRuntime->documentBusy(kept.documentId));
            checked = true;
        });
        WindowDialogs::getText(first.window.get(), "Track", "Name", QLineEdit::Normal, {});
        QVERIFY(checked);
        const auto audio = fixture.directory.filePath("import.wav");
        QVERIFY(TestSupport::writeWave(audio, QVector<float>(4800, 0.25f)));
        documentImportController->requestImport({audio});
        QVERIFY(first.context->hasPendingTasks());
    }
    first.window->close();
    QVERIFY(!windows.find(firstId));
    QTRY_VERIFY(importingWindow.isNull());
    QCOMPARE(last.context->m_coreRuntime->documentVersion(), kept);
    QVERIFY(last.window->isVisible());
    QVERIFY(QTest::qWaitForWindowExposed(last.window.get()));
    QVERIFY(!windows.terminating());
    const auto interaction = beginIsolatedDesktopInteraction();

    auto *title = last.window->titleBar();
    QVERIFY(title);
    auto *button = title->quickSystemButton(WindowControl::Close);
#ifdef Q_OS_WIN
    QVERIFY(button && button->isVisible());
#endif
    const auto closeLastWindow = [&] {
        if (!button) {
            last.window->close();
            return;
        }
        auto *window = last.window.get();
        const auto global = button->mapToGlobal(button->boundingRect().center());
        QTest::mouseClick(window, Qt::LeftButton, {}, window->mapFromGlobal(global).toPoint());
    };
    QFETCH(bool, dirty);
    auto &runtime = *last.context->m_coreRuntime;
    auto *bar = last.window->menuView();
    QVERIFY(bar);
    auto *closeProject = fileMenuAction(*bar, "Close");
    QVERIFY(closeProject);
    if (keepRunning)
        QCOMPARE(closeProject->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_W));
    if (!dirty && !keepRunning) {
        const auto previousId = runtime.documentVersion().documentId;
        closeProject->trigger();
        QVERIFY(runtime.documentVersion().documentId != previousId);
        QVERIFY(last.window->isVisible());
        QVERIFY(!windows.terminating());
    } else if (dirty) {
        {
            const SingletonRegistry::Scope scope(last.context->services());
            QVERIFY(runtime.project().renameTrack(
                {.expected = runtime.documentVersion()},
                Automation::TrackId(last.context->m_appModel->tracks().first()->id()),
                "Unsaved track"));
            QVERIFY(QMetaObject::invokeMethod(last.window.get(), "detachBottomPanel"));
        }
        const auto version = runtime.documentVersion();
        auto *detached = last.window->detachedPanelWindow();
        QVERIFY(detached && detached->isVisible());
        if (keepRunning) {
            auto *closePanel = fileMenuAction(*detached->menuView(), "Close");
            QVERIFY(closePanel);
            closePanel->trigger();
            QVERIFY(!detached->isVisible());
            QVERIFY(last.window->isVisible());
            QCOMPARE(runtime.documentVersion(), version);
            QVERIFY(QMetaObject::invokeMethod(last.window.get(), "detachBottomPanel"));
        }
        bool canceled = false;
        QTimer answer;
        answer.setInterval(10);
        connect(&answer, &QTimer::timeout, last.window.get(), [&] {
            auto *prompt = QApplication::activeModalWidget();
            if (!prompt)
                return;
            answer.stop();
            const auto modality = keepRunning ? Qt::WindowModal : Qt::ApplicationModal;
            const bool correctScope = prompt->windowModality() == modality;
            canceled = clickDialogButton(MainWindow::tr("Cancel")) && correctScope;
        });
        answer.start();
        closeLastWindow();
        QTRY_VERIFY(canceled);
        QVERIFY(!windows.terminating());
        QCOMPARE(runtime.documentVersion(), version);
        QVERIFY(detached->isVisible());
        QVERIFY(!last.context->m_historyManager->isOnSavePoint());
    }

    bool discarded = false;
    QTimer discardPrompt;
    discardPrompt.setInterval(10);
    connect(&discardPrompt, &QTimer::timeout, this, [&] {
        if (QApplication::activeModalWidget()) {
            discardPrompt.stop();
            discarded = clickDialogButton(MainWindow::tr("Don't save"));
        }
    });
    const auto close = [&] {
        if (dirty)
            discardPrompt.start();
        if (keepRunning && !dirty)
            closeProject->trigger();
        else
            closeLastWindow();
    };
    QPointer<MainWindow> closedWindow = last.window.get();
    if (keepRunning) {
        const auto closedId = runtime.documentVersion().documentId;
        const auto closedWindowId = runtime.windowId();
        const auto geometry = last.placement->saveGeometry();
        close();
        Automation::PublicAutomationHostServices services;
        windows.configureAutomation(services);
        QTRY_VERIFY(services.documentStatus().isEmpty());
        QVERIFY(services.windowStatus().isEmpty());
        QVERIFY(!windows.find(closedId));
        QVERIFY(!windows.terminating());
        QCOMPARE(appOptions->window()->mainWindowGeometry(), geometry);
        QTRY_VERIFY(!closedWindow);
        auto *appMenu = windows.findChild<MainMenuView *>();
        QVERIFY(appMenu);
        if (dirty)
            dockReopen(windows);
        else
            triggerFileCommand(*appMenu, "&New", 'n');
        QTRY_VERIFY(windows.active());
        auto *reopened = windows.active();
        QVERIFY(QTest::qWaitForWindowActive(reopened->window.get()));
        dockReopen(windows);
        QCOMPARE(services.windowStatus().size(), 1);
        QVERIFY(reopened->context->m_coreRuntime->windowId() != closedWindowId);
        QVERIFY(reopened->context->m_coreRuntime->documentVersion().documentId != closedId);
        QVERIFY(reopened->context->m_historyManager->isOnSavePoint());
        const auto path = fixture.directory.filePath("windowless.dspx");
        auto &model = *reopened->context->m_coreRuntime;
        {
            const SingletonRegistry::Scope scope(reopened->context->services());
            QVERIFY(model.documents().saveDocument({.expected = model.documentVersion()}, path));
        }
        auto *reopenedMenu = reopened->window->menuView();
        QVERIFY(reopenedMenu);
        triggerFileCommand(*reopenedMenu, "Close", 'w');
        QTRY_VERIFY(services.windowStatus().isEmpty());
        if (!dirty) {
            Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
            Automation::AutomationFileGuard files;
            QVERIFY(files.setConfiguredRoots({fixture.directory.path()}));
            Automation::AdmissionController admission;
            Automation::PublicAutomationRegistry registry(runtime, access, files, admission,
                                                           services);
            const auto rejected = registry.invoke("documents.open",
                                                  {{"path", path}, {"format_id", "midi"}});
            QVERIFY(!rejected);
            QCOMPARE(rejected.getError().fieldPath, QStringLiteral("format_id"));
            QVERIFY(services.windowStatus().isEmpty());
            openFromWindowlessMenu(*appMenu, windows, path);
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(services.windowStatus().size(), 1);
            windows.active()->window->close();
            QTRY_VERIFY(services.windowStatus().isEmpty());
        }
        QTimer::singleShot(0, this, [appMenu, dirty] {
            if (dirty) {
                QEvent quit(QEvent::Quit);
                QCoreApplication::sendEvent(qApp, &quit);
            } else {
                triggerFileCommand(*appMenu, "E&xit", 'q');
            }
        });
    } else {
        QTimer::singleShot(0, last.window.get(), close);
    }
    QSignalSpy quitting(qApp, &QCoreApplication::aboutToQuit);
    QTimer deadline;
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, this, [] { QCoreApplication::exit(1); });
    deadline.start(8000);
    QCOMPARE(QCoreApplication::exec(), 0);
    QCOMPARE(quitting.count(), 1);
    QCOMPARE(discarded, dirty);
    QVERIFY(windows.terminating());
    QVERIFY(!closedWindow || !closedWindow->isVisible());
}

void NativeDesktopTests::detachedPanelDiesWithItsMainWindow() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("Detached windows require a native window backend");
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    const auto detachEnabled = appOptions->developer()->enablePanelDetach;
    const auto restoreOptions =
        qScopeGuard([&] { appOptions->developer()->enablePanelDetach = detachEnabled; });
    appOptions->developer()->enablePanelDetach = true;

    auto window = std::make_unique<MainWindow>();
    TestSupport::placeWindowOnScreen(*window, {1100, 800});
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window.get()));
    QPointer<BottomPanelView> bottom = window->findChild<BottomPanelView *>();
    QVERIFY(bottom);
    TestSupport::clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    QPointer<DetachedPanelWindow> detached = window->detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());

    const auto *main = window.get();
    QPointer<QQuickItem> content = bottom->quickContent();
    QVERIFY(content && content->window() == detached);
    bool reattached = false;
    QObject observer;
    connect(content, &QQuickItem::windowChanged, &observer, [&](QQuickWindow *owner) {
        if (owner == main)
            reattached = true;
    });
    window.reset();
    QVERIFY(detached.isNull());
    QVERIFY(bottom.isNull());
    QVERIFY(content.isNull());
    QVERIFY2(!reattached, "Closing the project must not reattach its detached editor");
}

void NativeDesktopTests::cancelingExitKeepsTheRemainingProject_data() {
    QTest::addColumn<bool>("save");
    QTest::addColumn<bool>("restart");
    QTest::newRow("save-then-cancel") << true << false;
    QTest::newRow("discard-then-cancel") << false << true;
}

void NativeDesktopTests::cancelingExitKeepsTheRemainingProject() {
    QFETCH(bool, save);
    QFETCH(bool, restart);
    GuiDocumentFixture fixture;
    QVERIFY(fixture.initialize());
    DocumentWindowManager windows(*fixture.context);
    auto &a = windows.createDocument();
    QVERIFY(QTest::qWaitForWindowExposed(a.window.get()));
    auto &b = windows.createDocument();
    QVERIFY(QTest::qWaitForWindowExposed(b.window.get()));
    const auto documentA = a.context->m_coreRuntime->documentVersion().documentId;
    const auto documentB = b.context->m_coreRuntime->documentVersion().documentId;
    const auto path = fixture.directory.filePath("first.dspx");
    auto &runtime = *a.context->m_coreRuntime;
    QVERIFY(runtime.documents().saveDocument({.expected = runtime.documentVersion()}, path));
    const auto rename = [](auto &entry, const QString &name) {
        const SingletonRegistry::Scope scope(entry.context->services());
        auto &target = *entry.context->m_coreRuntime;
        return target.project().renameTrack(
            {.expected = target.documentVersion()},
            Automation::TrackId(entry.context->m_appModel->tracks().first()->id()), name);
    };
    QVERIFY(rename(a, "Edited A"));
    QVERIFY(rename(b, "Edited B"));
    windows.activate(b);
    QVERIFY2(QTest::qWaitForWindowActive(b.window.get()),
             qPrintable(QDebug::toString(QGuiApplication::focusWindow())));
    windows.activate(a);
    QVERIFY2(QTest::qWaitForWindowActive(a.window.get()),
             qPrintable(QDebug::toString(QGuiApplication::focusWindow())));
    QVERIFY(QMetaObject::invokeMethod(a.window.get(), "detachBottomPanel"));
    auto *detached = a.window->detachedPanelWindow();
    QVERIFY(detached && QTest::qWaitForWindowExposed(detached));
    const QRect available = a.window->screen()->availableGeometry().adjusted(16, 40, -16, -16);
    const QSize size = QSize(1000, 480).boundedTo(available.size());
    QRect ownerRect(QPoint(), size);
    ownerRect.moveTopRight(available.topRight());
    a.window->setGeometry(ownerRect);
    ownerRect.moveBottomLeft(available.bottomLeft());
    b.window->setGeometry(ownerRect);
    ownerRect.moveBottomRight(available.bottomRight());
    detached->setGeometry(ownerRect);
    EditorWorkspaceHost *editors[] = {a.window.get(), detached};
    for (auto *origin : editors) {
        auto *peer = origin == editors[0] ? editors[1] : editors[0];
        a.window->setWorkflowWindow(origin);
        QTimer::singleShot(0, this, [&] {
            const auto cancel = qScopeGuard([] { clickDialogButton(MainWindow::tr("Cancel")); });
            auto *prompt = QApplication::activeModalWidget();
            QVERIFY(prompt && QTest::qWaitForWindowFocused(prompt));
            QCOMPARE(prompt->windowHandle()->transientParent(), origin);
            QVERIFY2(origin->geometry().contains(prompt->frameGeometry().center()),
                     qPrintable(QDebug::toString(std::make_pair(prompt->frameGeometry(),
                                                                 origin->geometry()))));
            QVERIFY(WindowDialogs::blocks(*a.window));
            QVERIFY(WindowDialogs::blocks(*detached));
            QVERIFY(!WindowDialogs::blocks(*b.window));
            const auto clickPeerFromOtherProject = [&](QWidget *expected) {
                windows.activate(b);
                QVERIFY(QTest::qWaitForWindowActive(b.window.get()));
                QTest::mouseClick(peer, Qt::LeftButton, Qt::NoModifier,
                                  QPoint(40, 80));
                QVERIFY(QTest::qWaitForWindowFocused(expected));
            };
            clickPeerFromOtherProject(prompt);
            QVERIFY(!peer->close());
            QVERIFY(peer->isVisible());
            windows.activate(b);
            QVERIFY(QTest::qWaitForWindowActive(b.window.get()));
            windows.activate(a);
            QVERIFY(QTest::qWaitForWindowFocused(prompt));
            if (origin == detached) {
                QDialog child(prompt);
                child.setWindowModality(Qt::WindowModal);
                child.show();
                QVERIFY(QTest::qWaitForWindowFocused(&child));
                clickPeerFromOtherProject(&child);
            }
        });
        QVERIFY(!windows.close(a, TerminationSavePolicy::Prompt));
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!WindowDialogs::blocks(*peer));
    }
    QVERIFY(detached->isVisible());
    if (!restart)
        a.window->dockPanel();
    const QWindow *firstPromptOwner = restart ? static_cast<QWindow *>(detached) : a.window.get();
    const auto previousGeometry = appOptions->window()->mainWindowGeometry();
    int decisions = 0;
    bool applicationScope = true;
    QTimer answer;
    connect(&answer, &QTimer::timeout, this, [&] {
        auto *prompt = QApplication::activeModalWidget();
        if (!prompt || !prompt->windowHandle() || !prompt->windowHandle()->isExposed())
            return;
        applicationScope &= prompt->windowModality() == Qt::ApplicationModal;
        ++decisions;
        const auto respond = qScopeGuard([&] {
            clickDialogButton(decisions == 1 ? MainWindow::tr(save ? "Save" : "Don't save")
                                              : MainWindow::tr("Cancel"));
        });
        const auto *owner = decisions == 1 ? firstPromptOwner : b.window.get();
        QCOMPARE(prompt->windowHandle()->transientParent(), owner);
        const auto bounds = prompt->windowHandle()->frameGeometry();
        QVERIFY2(bounds.contains(owner->geometry().center()),
                 qPrintable(QDebug::toString(std::make_pair(bounds, owner->geometry()))));
    });
    answer.start(10);
    if (restart) {
        QCOMPARE(windows.terminate(TerminationMode::Restart, TerminationSavePolicy::Prompt),
                 TerminationRequestResult::Busy);
    } else {
        auto *bar = b.window->menuView();
        QVERIFY(bar);
        auto *exit = fileMenuAction(*bar, "E&xit");
        QVERIFY(exit && exit->isEnabled());
        exit->trigger();
    }
    answer.stop();
    QCOMPARE(decisions, 2);
    QVERIFY(applicationScope);
    QVERIFY(!windows.find(documentA));
    QCOMPARE(windows.find(documentB), &b);
    QCOMPARE(b.context->m_appModel->tracks().first()->name(), QStringLiteral("Edited B"));
    QVERIFY(!b.context->m_historyManager->isOnSavePoint());
    QVERIFY(!qApp->property("restart").toBool());
    QCOMPARE(appOptions->window()->mainWindowGeometry(), previousGeometry);
    AppModel disk;
    DspxProjectConverterUi converter;
    QString error;
    QVERIFY2(converter.load(path, &disk, error, IProjectConverter::NewProject), qPrintable(error));
    QCOMPARE(disk.tracks().first()->name() == QStringLiteral("Edited A"), save);
}

void NativeDesktopTests::newAndOpenFollowTheProjectWindowPreference() {
    using AppOptionsGlobal::ProjectWindowMode;
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    auto &runtime = *fixture.context->m_coreRuntime;
    const auto initial = runtime.settings().getSettings();
    QVERIFY(initial);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, initial.get().general)); });
    auto general = initial.get().general;
    general.projectWindowMode = ProjectWindowMode::Ask;
    QVERIFY(runtime.settings().updateGeneral({}, general));

    DocumentWindowManager windows(*fixture.context);
    auto &source = windows.createDocument();
    const auto original = fixture.directory.filePath("original.dspx");
    QVERIFY(runtime.documents().saveDocument({.expected = runtime.documentVersion()}, original));
    const auto first = fixture.directory.filePath("first.dspx");
    const auto second = fixture.directory.filePath("second.dspx");
    const auto third = fixture.directory.filePath("third.dspx");
    for (const auto &path : {first, second, third})
        QVERIFY(QFile::copy(original, path));
    QVERIFY(QMetaObject::invokeMethod(source.window.get(), "detachBottomPanel"));
    auto *detached = source.window->detachedPanelWindow();
    QVERIFY(detached);
    auto *menu = detached->menuView();
    QVERIFY(menu);

    const auto invoke = [&](const QString &button, bool remember, auto command) {
        bool asked = false;
        TestSupport::ModalDialogResponse<MessageDialog> response([&](MessageDialog &shown) {
            auto *dialog = &shown;
            asked = true;
            if (remember)
                QVERIFY(QTest::qWaitForWindowExposed(dialog));
            QCOMPARE(dialog->windowHandle()->transientParent(), detached);
            auto *check = TestSupport::visibleControl(QAccessible::queryAccessibleInterface(dialog),
                                                      QAccessible::CheckBox);
            QVERIFY(check && !check->state().checked);
            if (remember) {
                auto *control = qobject_cast<QQuickItem *>(check->object());
                QVERIFY(control && control->window());
                QPoint offset;
                auto *window = QQuickRenderControl::renderWindowFor(control->window(), &offset);
                QCOMPARE(window, dialog->windowHandle());
                QPoint hit;
                const auto centerHitsCheckbox = [&] {
                    hit = dialog->mapFromGlobal(check->rect().center());
                    const auto *host = qobject_cast<QQuickWidget *>(dialog->childAt(hit));
                    return host && host->quickWindow() == control->window();
                };
                const auto center = control->mapToScene(control->boundingRect().center()) + offset;
                QTRY_VERIFY2(centerHitsCheckbox(),
                             qPrintable(QStringLiteral("Accessible checkbox at %1 maps to %2, "
                                                       "but the Quick checkbox is centered at %3")
                                            .arg(QDebug::toString(check->rect()), QDebug::toString(hit),
                                                 QDebug::toString(center))));
                TestSupport::hoverWindowAtGlobal(*window, check->rect().center());
                QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, hit);
                QVERIFY(check->state().checked);
            }
            if (!button.isEmpty())
                QVERIFY(clickDialogButton(button));
        });
        command();
        QCOMPARE(asked, !button.isEmpty());
    };
    const auto newProject = [&] { menu->actionNew()->trigger(); };
    const auto originalId = runtime.documentVersion().documentId;
    invoke(MainWindow::tr("Cancel"), true, newProject);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(windows.documents().size(), 1U);
    QCOMPARE(runtime.documentVersion().documentId, originalId);
    QCOMPARE(appOptions->general()->projectWindowMode, ProjectWindowMode::Ask);
    invoke(MainWindow::tr("New Window"), false, newProject);
    QCOMPARE(windows.documents().size(), 2U);
    QCOMPARE(runtime.documentVersion().documentId, originalId);
    QCOMPARE(appOptions->general()->projectWindowMode, ProjectWindowMode::Ask);
    auto *other = windows.documents().back().get();
    const auto otherId = other->context->m_coreRuntime->documentVersion().documentId;

    invoke(MainWindow::tr("Current Window"), true, [&] {
        source.window->newOrOpenProject(detached, {original, first, second});
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(runtime.documentPath(), first);
    QTRY_VERIFY(windows.findPath(second) &&
                windows.findPath(second)->context->m_coreRuntime->documentPath() == second);
    QCOMPARE(windows.documents().size(), 3U);
    QCOMPARE(windows.find(otherId), other);
    QCOMPARE(AppOptions().general()->projectWindowMode, ProjectWindowMode::CurrentWindow);

    // A remembered current-window choice still needs the ordinary unsaved-changes decision.
    const auto track = Automation::TrackId(fixture.context->m_appModel->tracks().first()->id());
    QVERIFY(runtime.project().renameTrack({.expected = runtime.documentVersion()}, track,
                                          QStringLiteral("Unsaved")));
    const auto edited = runtime.documentVersion();
    bool savePrompt = false;
    QTimer cancelSave;
    connect(&cancelSave, &QTimer::timeout, this, [&] {
        if (auto *dialog = qobject_cast<Dialog *>(QApplication::activeModalWidget())) {
            cancelSave.stop();
            savePrompt =
                !qobject_cast<MessageDialog *>(dialog) && dialog->windowHandle()->transientParent() == detached;
            dialog->reject();
        }
    });
    cancelSave.start(5);
    newProject();
    QTRY_VERIFY(savePrompt);
    QTRY_VERIFY(!documentWorkflowController->busy());
    QCOMPARE(runtime.documentVersion(), edited);

    {
        AppOptionsDialog panel;
        TestSupport::openOptionsPage(panel, AppOptionsGlobal::General);
        auto *setting =
            TestSupport::settingsItem(panel.rootObject(), QStringLiteral("projectWindowMode"));
        QVERIFY(setting);
        TestSupport::chooseSetting(panel, setting,
                                   TestSupport::settingIndex(setting, int(ProjectWindowMode::Ask)));
        QCOMPARE(AppOptions().general()->projectWindowMode, ProjectWindowMode::Ask);
        panel.close();
    }
    invoke({}, false, [&] { menu->openRecentProject(second); });
    QCOMPARE(windows.documents().size(), 3U);
    invoke(MainWindow::tr("New Window"), true, [&] { menu->openRecentProject(third); });
    QTRY_VERIFY(windows.findPath(third) &&
                windows.findPath(third)->context->m_coreRuntime->documentPath() == third);
    QCOMPARE(AppOptions().general()->projectWindowMode, ProjectWindowMode::NewWindow);
    invoke({}, false, newProject);
    QCOMPARE(windows.documents().size(), 5U);
    QCOMPARE(runtime.documentVersion(), edited);

    const auto newWindow = [&](MainMenuView &bar, ProjectWindowMode mode) {
        general.projectWindowMode = mode;
        QVERIFY(runtime.settings().updateGeneral({}, general));
        auto *action = fileMenuAction(bar, "New Window");
        QVERIFY(action && action->isEnabled());
        const auto before = windows.documents().size();
        invoke({}, false, [&] { action->trigger(); });
        QCOMPARE(windows.documents().size(), before + 1);
        const auto &created = *windows.documents().back();
        QVERIFY(created.window->isVisible());
        QVERIFY(created.context->m_coreRuntime->documentPath().isEmpty());
        QVERIFY(created.context->m_historyManager->isOnSavePoint());
        QCOMPARE(runtime.documentVersion(), edited);
        QCOMPARE(AppOptions().general()->projectWindowMode, mode);
    };
    auto *mainMenu = source.window->menuView();
    QVERIFY(mainMenu);
    newWindow(*mainMenu, ProjectWindowMode::Ask);
    newWindow(*menu, ProjectWindowMode::CurrentWindow);
}

void NativeDesktopTests::detachedPlaybackAndProjectClipboard() {
    if (!qEnvironmentVariableIsSet("DSEL_TEST_GUI_LIFECYCLE")) {
        runIsolatedDesktopCase();
        return;
    }
    GuiAppFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    QVERIFY(selectFixtureAudioOutput());
    DocumentWindowManager windows(*fixture.context);
    auto &a = windows.createDocument();
    auto &b = windows.createDocument();
    QVERIFY(QTest::qWaitForWindowExposed(b.window.get()));
    const auto interaction = beginIsolatedDesktopInteraction();
    auto &first = *a.context->m_coreRuntime;
    auto &second = *b.context->m_coreRuntime;
    QVERIFY(QMetaObject::invokeMethod(a.window.get(), "detachBottomPanel"));
    auto *detached = a.window->detachedPanelWindow();
    QVERIFY(detached && QTest::qWaitForWindowExposed(detached));
    detached->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(detached));
    auto *sourceTrack = a.context->m_appModel->tracks().first();
    auto *targetTrack = b.context->m_appModel->tracks().first();
    auto *clip = sourceTrack->clips().toList().first();
    const SingerIdentifier sourceVoice{"lead", "source", QVersionNumber(1, 0)};
    sourceTrack->setSingerAndSpeakerInfo(SingerInfo(sourceVoice), {});
    const auto sourceCount = sourceTrack->clips().count();
    const auto targetCount = targetTrack->clips().count();
    TrackController::setSelectedClips({clip->id()});
    TrackController::copySelectedClips();
    const auto bytes = QApplication::clipboard()->mimeData()->data(
        ControllerGlobal::ElemMimeType.at(ControllerGlobal::Clip));
    QVERIFY(!bytes.isEmpty());
    const auto versionA = first.documentVersion();
    {
        const SingletonRegistry::Scope scope(b.context->services());
        QVERIFY(second.timeline().setTempo({.expected = second.documentVersion()}, 0, 60));
        DecodedClipsPayload copy(QJsonDocument::fromJson(bytes).object());
        TrackController::pasteClips(copy.info(), 1920, 0);
        QCOMPARE(targetTrack->clips().count(), targetCount + 1);
        auto *pasted = qobject_cast<SingingClip *>(targetTrack->clips().toList().last());
        QVERIFY(pasted);
        QCOMPARE(pasted->start(), 1920);
        QCOMPARE(pasted->singerIdentifier(), sourceVoice);
        QVERIFY(!pasted->usesTrackVoiceContext());
        auto *handler = AudioContext::instance()->getContextFromTrack(targetTrack)
                            ->findChild<TrackInferenceHandler *>();
        QVERIFY(handler);
        auto *output = AudioSystem::outputSystem();
        const double oldRate = output->outputContext()->adoptedSampleRate();
        const double newRate = oldRate == 44100 ? 48000 : 44100;
        {
            const SingletonRegistry::Scope initiating(a.context->services());
            const auto restoreRate = qScopeGuard([&] { output->setAdoptedSampleRate(oldRate); });
            QVERIFY(output->setAdoptedSampleRate(newRate));
            // At 60 BPM the pasted clip starts four seconds into project B.
            QVERIFY(std::ranges::any_of(handler->clipSeries()->clips(), [newRate](const auto &c) {
                return c.position() == qRound64(4 * newRate);
            }));
        }
        QVERIFY(second.history().undo({.expected = second.documentVersion()}));
        QCOMPARE(targetTrack->clips().count(), targetCount);
    }
    QCOMPARE(sourceTrack->clips().count(), sourceCount);
    QCOMPARE(first.documentVersion(), versionA);
    QVERIFY(first.playback().play({.expected = first.documentVersion()}));
    QCOMPARE(a.context->m_playbackController->playbackStatus(), PlaybackGlobal::Playing);
    {
        const SingletonRegistry::Scope scope(b.context->services());
        QVERIFY(second.playback().play({.expected = second.documentVersion()}));
        windows.activate(b);
        QTRY_COMPARE(QGuiApplication::focusWindow(), b.window.get());
        QCOMPARE(b.context->m_playbackController->playbackStatus(), PlaybackGlobal::Playing);
        QTest::keyClick(b.window.get(), Qt::Key_Space);
        QTRY_COMPARE(b.context->m_playbackController->playbackStatus(), PlaybackGlobal::Paused);
        QVERIFY(second.playback().seek({.expected = second.documentVersion()}, 2400));
    }
    QCOMPARE(a.context->m_playbackController->playbackStatus(), PlaybackGlobal::Playing);
    QVERIFY(AudioSystem::outputSystem()->setDevice(QStringLiteral("Output B")));
    QCOMPARE(a.context->m_playbackController->playbackStatus(), PlaybackGlobal::Stopped);
    QCOMPARE(b.context->m_playbackController->playbackStatus(), PlaybackGlobal::Stopped);
}

void NativeDesktopTests::exitRemembersTheLastEditorGeometry_data() {
    QTest::addColumn<bool>("detach");
    QTest::newRow("main-window") << false;
    QTest::newRow("detached-window") << true;
}

void NativeDesktopTests::exitRemembersTheLastEditorGeometry() {
    QFETCH(bool, detach);
    if (!qEnvironmentVariableIsSet("DSEL_TEST_GUI_LIFECYCLE")) {
        runIsolatedDesktopCase();
        return;
    }
    GuiAppFixture fixture;
    QVERIFY(fixture.initialize());
    DocumentWindowManager windows(*fixture.context);
    auto &first = windows.createDocument();
    auto &second = windows.createDocument();
    const auto interaction = beginIsolatedDesktopInteraction();
    TestSupport::placeWindowOnScreen(*first.window, {1090, 650});
    // A high-DPI desktop can be smaller than an editor's minimum size.
    second.window->setMinimumHeight(second.window->screen()->availableGeometry().height() + 1);
    second.window->showMaximized();
    QVERIFY(QTest::qWaitForWindowExposed(second.window.get()));
    second.window->raise();
    second.window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(second.window.get()));
    windows.activate(first);
    QVERIFY(QTest::qWaitForWindowActive(first.window.get()));
    const auto oldDetached = appOptions->window()->detachedPanelGeometry();
    if (detach) {
        QVERIFY(QMetaObject::invokeMethod(first.window.get(), "detachBottomPanel"));
        auto *editor = first.window->detachedPanelWindow();
        QVERIFY(editor && QTest::qWaitForWindowExposed(editor));
        editor->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(editor));
    }
    QCOMPARE(windows.active(), &first);
    const auto expected = first.placement->saveGeometry();
    QVERIFY(expected != second.placement->saveGeometry());
    const auto detached = detach ? first.window->detachedGeometry() : oldDetached;
    QCOMPARE(windows.terminate(TerminationMode::Exit, TerminationSavePolicy::Discard),
             TerminationRequestResult::Accepted);
    QCOMPARE(appOptions->window()->mainWindowGeometry(), expected);
    QCOMPARE(appOptions->window()->detachedPanelGeometry(), detached);
}
