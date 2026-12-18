#include "MainWindow.h"
#include "AppContext.h"
#include "DocumentWindowManager.h"
#include "Automation/CoreRuntime.h"
#include <lite/GUI/Utils/WindowDialogs.h>

#ifdef Q_OS_WIN
#  include <Windows.h>
#  include <WinUser.h>
#endif

#include "Bootstrap/ShutdownMonitor.h"
#include "Bootstrap/WindowPlacement.h"
#include "Controller/EditorViewController.h"
#include "Controller/AudioDecodingController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/TrackController.h"
#include "Controller/UndoRedoController.h"
#include "Modules/Import/DocumentImportController.h"
#include "Modules/Import/ExternalFileClassifier.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/SystemWindowButton.h>
#include <lite/GUI/Controls/SilentSplitter.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Theme/ThemeLoader.h>
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/ResourceCheck/AudioResourcePage.h"
#include "UI/Dialogs/ResourceCheck/ResourceCheckDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/Common/EditorShortcutUtils.h"
#include "UI/Views/Common/SegmentedTabBar.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Views/MainTitleBar/FilePopupWidget.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/EventDiagFilter.h"
#include "UI/Window/LogWindow.h"

#include <QStackedWidget>
#include <QTimer>
#include "UI/Views/MainTitleBar/ActionButtonsView.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include <lite/GUI/Utils/WindowFrameUtils.h>

#include <QApplication>
#include <QFileInfo>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QMimeData>
#include <QProcess>
#include <QShortcut>
#include <QScopeGuard>
#include <QSplitter>
#include <QWindow>
#include <QWKWidgets/widgetwindowagent.h>

#include <algorithm>

#include <cmath>
#include <utility>

MainWindow::MainWindow() {
    ObjectContext::bind(this);
    setProperty("dsMainWindow", true);
    setProperty("dsProjectWindow", QVariant::fromValue<QObject *>(this));
    setAcceptDrops(true);

    m_useNativeFrame = appOptions->appearance()->effectiveUseNativeFrame();
#ifdef Q_OS_MAC
    if (!m_useNativeFrame) {
        // Expand the native client area, then opt out of QWidget's automatic
        // safe-area padding. Cocoa still reports the native title bar as unsafe
        // in a full-size content view. Otherwise QMainWindow's layout reserves
        // that row again, above our title bar and its traffic-light area.
        setWindowFlag(Qt::ExpandedClientAreaHint, true);
        setWindowFlag(Qt::NoTitleBarBackgroundHint, true);
        setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
    }
#endif
    auto useNativeFrame = m_useNativeFrame;
    setProperty(EditorShortcutUtils::kEditorWindowProperty, true);
    m_mainMenu = new MainMenuView(this);
    auto sections = TitleBarSections::forMainWindow(useNativeFrame);
    sections.mainMenu = mainMenuInWindow();
    m_titleBar = new MainTitleBar(m_mainMenu, this, sections);

    if (!useNativeFrame) {
        auto agent = new QWK::WidgetWindowAgent(this);
        agent->setup(this);
        agent->setTitleBar(m_titleBar);
        // Custom buttons exist only on platforms that have no native ones left.
        if (m_titleBar->minimizeButton()) {
            agent->setSystemButton(QWK::WindowAgentBase::Minimize, m_titleBar->minimizeButton());
            agent->setSystemButton(QWK::WindowAgentBase::Maximize, m_titleBar->maximizeButton());
            agent->setSystemButton(QWK::WindowAgentBase::Close, m_titleBar->closeButton());

            connect(m_titleBar, &MainTitleBar::minimizeTriggered, this,
                    &MainMenuView::showMinimized);
            connect(m_titleBar, &MainTitleBar::maximizeTriggered, this, [this](bool max) {
                if (max)
                    showMaximized();
                else
                    showNormal();
                emulateLeaveEvent(m_titleBar->maximizeButton());
            });
            connect(m_titleBar, &MainTitleBar::closeTriggered, this, &MainWindow::close);
        }
#ifdef Q_OS_MAC
        // macOS keeps its traffic lights and only repositions them. The area has
        // to be set after setTitleBar(), which clears it on macOS.
        agent->setSystemButtonArea(m_titleBar->trafficLightArea());
        // Keep the AppKit title hidden as well as its background transparent.
        WindowFrameUtils::mergeTitleBarIntoContent(this);
#endif
        agent->setHitTestVisible(m_titleBar->menuView());
        agent->setHitTestVisible(m_titleBar->actionButtonsView());
        agent->setHitTestVisible(m_titleBar->playbackView());
        agent->setHitTestVisible(m_titleBar->titleComboBox());
    } else {
        // With a native frame there is no window agent to turn a double click on
        // the title bar into a zoom, and the platform's own title bar is a
        // separate strip above this row. The custom title bar handles it itself,
        // so double clicking anywhere on the title bar behaves the same.
        connect(m_titleBar, &MainTitleBar::doubleClicked, this, [this] {
            if (isFullScreen())
                return;
            if (isMaximized())
                showNormal();
            else
                showMaximized();
        });
    }

    // Connect file popup actions
    auto *filePopup = m_titleBar->titleComboBox()->popupWidget();
    connect(filePopup, &FilePopupWidget::newProjectClicked, m_mainMenu->actionNew(),
            &QAction::trigger);
    connect(filePopup, &FilePopupWidget::openProjectClicked, m_mainMenu->actionOpen(),
            &QAction::trigger);
    connect(filePopup, &FilePopupWidget::openRecentProject, m_mainMenu,
            &MainMenuView::openRecentProject);

    ThemeManager::instance()->addStyleRoot(this);

    auto themeReloadShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F5), this);
    connect(themeReloadShortcut, &QShortcut::activated, this, [this] {
        if (!ThemeManager::instance()->reloadCurrentTheme()) {
            qWarning() << "Failed to reload theme:" << ThemeLoader::lastError();
            Toast::show(tr("Failed to reload theme"));
        } else {
            Toast::show(tr("Theme reloaded"));
        }
    });

    Dialog::setGlobalContext(this);
    Toast::setGlobalContext(this);
    // The inference engine may reset an unusable execution provider during
    // startup; the notice can arrive before or after this window is built, so
    // report it once and consume it.
    const auto showUnavailableProviderNotice = [this] {
        const auto provider = appStatus->unavailableExecutionProvider.get();
        if (provider.isEmpty())
            return;
        appStatus->unavailableExecutionProvider = QString();
        Toast::show(tr("Execution provider %1 is unavailable and was reset to CPU.").arg(provider));
    };
    connect(appStatus, &AppStatus::unavailableExecutionProviderChanged, this,
            [showUnavailableProviderNotice](const QString &) { showUnavailableProviderNotice(); });
    showUnavailableProviderNotice();
    // Report and consume the initialization failure once, including failures before window
    // creation.
    const auto showInferenceEngineErrorNotice = [this] {
        const auto error = appStatus->inferenceEngineError.get();
        if (error.isEmpty())
            return;
        appStatus->inferenceEngineError = QString();
        Toast::show(tr("Failed to initialize the inference engine: %1").arg(error));
    };
    connect(appStatus, &AppStatus::inferenceEngineErrorChanged, this,
            [showInferenceEngineErrorNotice](const QString &) {
                showInferenceEngineErrorNotice();
            });
    showInferenceEngineErrorNotice();
    documentWorkflowController->setUi(this);
    connect(documentWorkflowController, &DocumentWorkflowController::documentIdentityChanged, this,
            &MainWindow::updateWindowTitle);
    connect(historyManager, &HistoryManager::savePointChanged, this,
            &MainWindow::updateWindowTitle);
    connect(historyManager, &HistoryManager::undoRedoChanged, this, &MainWindow::updateWindowTitle);
    connect(documentWorkflowController, &DocumentWorkflowController::terminationApproved, this,
            [this](const TerminationMode mode) {
                // This handler is the GUI's formal exit commit. The commit comes first
                // on purpose: the watchdog budget and the closing fence have to be in
                // place before the queued close(), before the task pool wait and
                // before any synchronous log can take the main thread. A stall from
                // here on is therefore bounded, and the document can no longer change.
                documentWorkflowController->commitShutdown();
                m_restartRequested = mode == TerminationMode::Restart;
                m_documentCloseApproved = true;
                QTimer::singleShot(0, this, [this] { close(); });
            });

    ObjectContext::connect(
        appOptions, &AppOptions::optionsChanged, this,
        [this](const AppOptionsGlobal::Option option) {
            if (option == AppOptionsGlobal::DeveloperOptions || option == AppOptionsGlobal::All)
                updateDiagnosticFilter();
            if (option == AppOptionsGlobal::DeveloperOptions || option == AppOptionsGlobal::All)
                updatePanelDetachEnabled();
            if (option == AppOptionsGlobal::DeveloperOptions || option == AppOptionsGlobal::All) {
                updateLogWindowVisible();
                m_titleBar->setInWindowMenu(mainMenuInWindow());
            }
        });
    updateDiagnosticFilter();
    updateLogWindowVisible();

    connect(taskManager, &TaskManager::allDone, this, &MainWindow::onAllDone);

    connect(audioDecodingController, &AudioDecodingController::resolveSessionFinished, this,
            [this](const QList<int> &missingClipIds, const QList<int> &unconfirmedClipIds, int) {
                if (missingClipIds.isEmpty() && unconfirmedClipIds.isEmpty())
                    return;
                const auto dialog = new ResourceCheckDialog(this);
                dialog->setAttribute(Qt::WA_DeleteOnClose);
                dialog->addPage(new AudioResourcePage(missingClipIds, unconfirmedClipIds));
                dialog->finalizePages();
                dialog->show();
            });

    m_trackEditorView = new TrackEditorView;
    m_bottomPanelView = new BottomPanelView(this);
    connect(m_bottomPanelView, &BottomPanelView::detachRequested, this,
            &MainWindow::detachBottomPanel);
    connect(m_bottomPanelView, &BottomPanelView::currentPageChanged, this, [this] {
        if (m_detachedWindow)
            m_detachedWindow->setTitleSuffix(m_bottomPanelView->currentPageName());
    });
    updatePanelDetachEnabled();

    m_splitter = new SilentSplitter;
    m_splitter->setOrientation(Qt::Vertical);
    m_splitter->addWidget(m_trackEditorView);
    m_splitter->addWidget(m_bottomPanelView);
    // 让轨道编辑器高度较小，剪辑编辑器高度较大，且在纵向拉伸窗口时优先拉伸钢琴卷帘
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 100);
    m_splitter->setContentsMargins(6, 0, 6, 0);
    connect(m_splitter, &QSplitter::splitterMoved, this, &MainWindow::onSplitterMoved);

    auto mainLayout = new QVBoxLayout;
    mainLayout->addWidget(m_titleBar);
    mainLayout->addWidget(m_splitter);
    mainLayout->setSpacing(0);
    mainLayout->setContentsMargins(0, 0, 0, 6);

    auto mainWidget = new QWidget;
    mainWidget->setLayout(mainLayout);

    this->setCentralWidget(mainWidget);
    editorViewController->setView(this);

    QTimer::singleShot(0, this, [this] {
        const auto sizes = m_splitter->sizes();
        if (sizes.size() >= 2 && sizes.at(0) > 0 && sizes.at(1) > 0)
            m_splitterState = m_splitter->saveState();
    });

    ThemeManager::instance()->addWindow(this);
    documentWorkflowController->initializeNewDocument();

    connect(undoRedoController, &UndoRedoController::focusNavigationRequested, this,
            [this](const bool undo) {
                Toast::show(undo ? tr("Press Undo again to apply")
                                 : tr("Press Redo again to apply"));
            });
}

MainWindow::~MainWindow() {
    // The detached window has no QWidget parent, so nothing destroys it
    // implicitly. Dock the panel back first, then tear the window down before
    // its placement (which filters the window) and before the panel itself is
    // reclaimed by the QObject tree.
    if (m_bottomPanelDetached)
        attachBottomPanel();
    m_detachedPlacement.reset();
    m_detachedWindow.reset();
#ifdef Q_OS_WIN
    ShutdownBlockReasonDestroy(reinterpret_cast<HWND>(this->winId()));
#endif
    editorViewController->setView(nullptr);
    documentWorkflowController->setUi(nullptr);
    ThemeManager::instance()->removeWindow(this);
}

void MainWindow::updateDiagnosticFilter() {
    const bool enabled = appOptions->developer()->enableDiagnostics;
    if (enabled && !m_eventDiagFilter) {
        m_eventDiagFilter = new EventDiagFilter(this);
        qApp->installEventFilter(m_eventDiagFilter);
    } else if (!enabled && m_eventDiagFilter) {
        qApp->removeEventFilter(m_eventDiagFilter);
        delete m_eventDiagFilter;
        m_eventDiagFilter = nullptr;
    }
}

void MainWindow::updateLogWindowVisible() {
    const bool enabled = appOptions->developer()->showLogWindow;
    if (enabled) {
        // Create lazily on first use; keep instance (and its history) when hidden
        if (!m_logWindow)
            m_logWindow = new LogWindow(this);
        m_logWindow->show();
        m_logWindow->raise();
    } else if (m_logWindow) {
        m_logWindow->hide();
    }
}

void MainWindow::updatePanelDetachEnabled() {
    const bool enabled = appOptions->developer()->enablePanelDetach;
    if (!enabled && m_bottomPanelDetached)
        attachBottomPanel();
    m_bottomPanelView->titleBar()->setDetachButtonVisible(enabled);
}

DetachedPanelWindow *MainWindow::detachedPanelWindow() const {
    return m_detachedWindow.get();
}

bool MainWindow::mainMenuInWindow() const {
    return !m_mainMenu->isNativeMenuBar() && !appOptions->developer()->hideMainMenuInWindow;
}

void MainWindow::updateWindowTitle() {
    const auto document = documentWorkflowController->documentSnapshot();
    if (!document)
        return;
    const auto displayName = !document->path.isEmpty()
                                 ? QFileInfo(document->path).completeBaseName()
                                 : documentWorkflowController->projectName();
    setWindowTitle((document->saved ? QString() : QStringLiteral("● ")) + displayName);
    updateShutdownBlockReason();
}

bool MainWindow::event(QEvent *event) {
    // Keep the right-edge workaround filter attached to the platform window,
    // re-installing it whenever the native window is recreated (e.g. by
    // setWindowFlag calls).
    if (event->type() == QEvent::WinIdChange) {
        if (auto *window = windowHandle()) {
            ObjectContext::bind(window);
            window->installEventFilter(this);
        }
    } else if (event->type() == QEvent::Show && !m_useNativeFrame) {
        // Show arrives before AppKit attaches the NSWindow to the NSView, so the
        // first merge attempt can find [nsview window] nil and return without
        // doing anything. Repeat it from the event loop and on the first
        // activation, both of which happen once the window is really on screen.
        QTimer::singleShot(0, this, [this] { WindowFrameUtils::mergeTitleBarIntoContent(this); });
    } else if (event->type() == QEvent::WindowActivate && !m_useNativeFrame) {
        WindowFrameUtils::mergeTitleBarIntoContent(this);
    }
    return QMainWindow::event(event);
}

void MainWindow::changeEvent(QEvent *event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        updateWindowTitle();
        // Panel pages retranslate in their own LanguageChange handler, which may
        // run after this one. Refresh the taskbar title once they are done.
        QTimer::singleShot(0, this, [this] {
            if (m_detachedWindow)
                m_detachedWindow->setTitleSuffix(m_bottomPanelView->currentPageName());
        });
    }
}

void MainWindow::openAppOptions(const AppOptionsGlobal::Option option,
                                QWidget *requestingWindow) {
    // A detached panel window owns the menu that triggered this action. Parent
    // the modal to that top-level window so it sits above it in the native
    // z-order and follows its activation state.
    auto *hostWindow = requestingWindow ? requestingWindow->window() : this;
    AppOptionsDialog::showStandaloneDialog(option, hostWindow);
}

QWidget *MainWindow::documentWorkflowParentWidget() {
    return m_workflowWindow ? m_workflowWindow.data() : this;
}

void MainWindow::setWorkflowWindow(QWidget *origin) {
    m_workflowWindow = origin ? origin->window() : this;
}

std::optional<AppOptionsGlobal::ProjectWindowMode>
    MainWindow::chooseProjectWindow(const QString &path, bool multiple) {
    using AppOptionsGlobal::ProjectWindowMode;
    QString message;
    if (path.isEmpty())
        message = tr("Where would you like to create the new project?");
    else if (multiple)
        message =
            tr("Where would you like to open %1? Additional projects open in separate windows.")
                .arg(QFileInfo(path).fileName());
    else
        message = tr("Where would you like to open %1?").arg(QFileInfo(path).fileName());
    MessageDialog dialog(path.isEmpty() ? tr("New Project") : tr("Open Project"), message,
                         documentWorkflowParentWidget());
    dialog.setProjectModal();
    dialog.addCheckBox(tr("Remember my choice"));
    dialog.addAccentButton(tr("New Window"), static_cast<int>(ProjectWindowMode::NewWindow),
                           QDialogButtonBox::AcceptRole);
    dialog.addButton(tr("Current Window"), static_cast<int>(ProjectWindowMode::CurrentWindow),
                     QDialogButtonBox::ActionRole);
    dialog.addButton(tr("Cancel"), -1, QDialogButtonBox::RejectRole);

    auto *workflow = documentWorkflowController;
    workflow->setDecisionPending(true);
    const auto release = qScopeGuard([workflow] { workflow->setDecisionPending(false); });
    const int answer = dialog.exec();
    if (answer < 0)
        return std::nullopt;
    const auto selected = static_cast<ProjectWindowMode>(answer);
    if (dialog.isCheckBoxChecked()) {
        auto &settings = AppContext::instance<Automation::CoreRuntime>()->settings();
        auto snapshot = settings.getSettings();
        if (snapshot) {
            auto general = snapshot.get().general;
            general.projectWindowMode = selected;
            if (settings.updateGeneral({}, general))
                return selected;
        }
        Toast::show(tr("Could not save the project window preference."));
    }
    return selected;
}

void MainWindow::newOrOpenProject(QWidget *origin, const QStringList &paths,
                                  std::optional<AppOptionsGlobal::ProjectWindowMode> windowMode) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    auto *manager = DocumentWindowManager::instance();
    if (!manager) {
        setWorkflowWindow(origin);
        if (paths.isEmpty())
            documentWorkflowController->requestNew();
        else
            documentWorkflowController->requestOpen(paths.first());
        return;
    }
    if (manager->terminating())
        return;
    const auto firstNew = std::find_if(paths.cbegin(), paths.cend(), [manager](const QString &path) {
        return !manager->findPath(path);
    });
    if (!paths.isEmpty() && firstNew == paths.cend()) {
        manager->open({paths.last()});
        return;
    }
    auto *source = manager->find(AppContext::instance<AppContext>());
    if (!source)
        return;
    auto &runtime = *source->context->m_coreRuntime;
    if (documentWorkflowController->busy() ||
        runtime.documentBusy(runtime.documentVersion().documentId)) {
        showDocumentWorkflowBusy();
        return;
    }

    setWorkflowWindow(origin);
    auto mode = windowMode.value_or(appOptions->general()->projectWindowMode);
    if (mode == AppOptionsGlobal::ProjectWindowMode::Ask) {
        const auto choice = chooseProjectWindow(paths.isEmpty() ? QString{} : *firstNew,
                                                paths.size() > 1);
        if (!choice)
            return;
        mode = *choice;
    }
    const bool useCurrent = mode == AppOptionsGlobal::ProjectWindowMode::CurrentWindow;
    if (paths.isEmpty()) {
        if (useCurrent)
            documentWorkflowController->requestNew();
        else
            manager->createDocument();
        return;
    }
    manager->open(paths, useCurrent ? source : nullptr);
}

SaveDecision MainWindow::askDocumentSaveDecision() {
    return askCloseDecision({}, false);
}

SaveDecision MainWindow::askCloseDecision(const QString &progress, bool applicationModal) {
    SaveDecision decision = SaveDecision::Cancel;
    Dialog dialog(documentWorkflowParentWidget());
    dialog.setWindowTitle(tr("Warning"));
    const auto name = documentWorkflowController->projectName();
    const auto title = tr("Save changes to %1?").arg(name.isEmpty() ? windowTitle() : name);
    dialog.setTitle(progress.isEmpty() ? title : QStringLiteral("(%1) %2").arg(progress, title));
    if (applicationModal)
        dialog.setWindowModality(Qt::ApplicationModal);
    else
        dialog.setProjectModal();

    auto btnSave = new AccentButton(tr("Save"));
    connect(btnSave, &AccentButton::clicked, &dialog, [&] {
        decision = SaveDecision::Save;
        dialog.accept();
    });
    dialog.setPositiveButton(btnSave);

    auto btnDoNotSave = new Button(tr("Don't save"));
    connect(btnDoNotSave, &Button::clicked, &dialog, [&] {
        decision = SaveDecision::Discard;
        dialog.accept();
    });
    dialog.setNegativeButton(btnDoNotSave, QDialogButtonBox::DestructiveRole);

    auto btnCancel = new Button(tr("Cancel"));
    connect(btnCancel, &Button::clicked, &dialog, [&] {
        decision = SaveDecision::Cancel;
        dialog.reject();
    });
    dialog.setNeutralButton(btnCancel, QDialogButtonBox::RejectRole);
    dialog.exec();
    return decision;
}

QString MainWindow::chooseDocumentSavePath(const QString &suggestedPath) {
    const auto *manager = DocumentWindowManager::instance();
    return WindowDialogs::getSaveFileName(
        documentWorkflowParentWidget(), tr("Save project"), suggestedPath,
        tr("DiffScope Project File (*.dspx)"), nullptr,
        manager && manager->terminating() ? Qt::ApplicationModal : Qt::WindowModal);
}

bool MainWindow::confirmOpenWithoutPackageMetadata() {
    MessageDialog dialog(tr("Package scan failed"),
                         tr("Singer package metadata is not available. Open the project anyway?"),
                         documentWorkflowParentWidget());
    dialog.setProjectModal();
    dialog.setTitle(tr("Package scan failed"));
    dialog.addAccentButton(tr("Open Anyway"), 1, QDialogButtonBox::AcceptRole);
    dialog.addButton(tr("Cancel"), 0, QDialogButtonBox::RejectRole);
    return dialog.exec() == 1;
}

void MainWindow::showDocumentWorkflowError(const ProjectOperationError &error) {
    MessageDialog dialog({}, {}, documentWorkflowParentWidget());
    dialog.setProjectModal();
    dialog.setWindowTitle(tr("Error"));
    dialog.setTitle(error.title);
    dialog.setMessage(error.message);
    dialog.addAccentButton(tr("OK"), 1, QDialogButtonBox::AcceptRole);
    dialog.exec();
}

void MainWindow::showDocumentWorkflowBusy() {
    Toast::show(tr("Another document operation is already in progress"));
}

EditorViewState MainWindow::captureEditorViewState() const {
    const auto *clipEditor = m_bottomPanelView->clipEditorView();
    return {
        .trackPanel = m_trackEditorView->viewState(),
        .layout =
            {
                     .trackPanelVisible = !appStatus->trackPanelCollapsed,
                     .bottomPanelVisible = !appStatus->bottomPanelCollapsed,
                     .pianoRollVisible = clipEditor->regionVisible(EditorViewGlobal::Region::PianoRoll),
                     .parametersVisible =
                    clipEditor->regionVisible(EditorViewGlobal::Region::Parameters),
                     .bottomPanelPageId = m_bottomPanelView->currentPageId(),
                     .activeRegion = editorViewController->activeRegion(),
                     .focusedRegion = focusedEditorRegion(),
                     },
        .pianoRoll = clipEditor->viewState(),
        .parameters = clipEditor->parameterViewState(),
    };
}

bool MainWindow::restoreEditorViewState(const EditorViewState &state) {
    const auto finite = [](const double value) { return std::isfinite(value); };
    const auto &layout = state.layout;
    const bool focusedRegionVisible =
        layout.focusedRegion == EditorViewGlobal::Region::None ||
        (layout.focusedRegion == EditorViewGlobal::Region::TrackPanel &&
         layout.trackPanelVisible) ||
        (layout.bottomPanelVisible && layout.bottomPanelPageId == QStringLiteral("ClipEditor") &&
         ((layout.focusedRegion == EditorViewGlobal::Region::PianoRoll &&
           layout.pianoRollVisible) ||
          (layout.focusedRegion == EditorViewGlobal::Region::Parameters &&
           layout.parametersVisible)));
    if ((!state.layout.trackPanelVisible && !state.layout.bottomPanelVisible) ||
        (!state.layout.pianoRollVisible && !state.layout.parametersVisible) ||
        !focusedRegionVisible || !m_bottomPanelView->hasPage(state.layout.bottomPanelPageId) ||
        !m_bottomPanelView->clipEditorView()->supportsEditMode(state.pianoRoll.editMode) ||
        !finite(state.trackPanel.centerTick) || !finite(state.trackPanel.centerTrackIndex) ||
        !finite(state.trackPanel.horizontalScale) || !finite(state.trackPanel.verticalScale) ||
        state.trackPanel.horizontalScale <= 0 || state.trackPanel.verticalScale <= 0 ||
        !finite(state.pianoRoll.centerTick) || !finite(state.pianoRoll.centerKeyIndex) ||
        !finite(state.pianoRoll.horizontalScale) || !finite(state.pianoRoll.verticalScale) ||
        state.pianoRoll.horizontalScale <= 0 || state.pianoRoll.verticalScale <= 0 ||
        state.parameters.foreground <= ParamInfo::Pitch ||
        state.parameters.foreground >= ParamInfo::Unknown ||
        state.parameters.background < ParamInfo::Expressiveness ||
        state.parameters.background == ParamInfo::SpeakerMix ||
        state.parameters.background > ParamInfo::Unknown ||
        state.parameters.editMode < EditorViewGlobal::ParameterEditMode::Draw ||
        state.parameters.editMode > EditorViewGlobal::ParameterEditMode::Anchor ||
        !finite(state.parameters.centerRatio) || state.parameters.centerRatio < 0.0 ||
        state.parameters.centerRatio > 1.0 || !finite(state.parameters.verticalScale) ||
        state.parameters.verticalScale < 1.0) {
        return false;
    }

    m_bottomPanelView->setCurrentPageId(state.layout.bottomPanelPageId);
    setEditorPanelVisibility(state.layout.trackPanelVisible, state.layout.bottomPanelVisible);
    m_trackEditorView->setViewScale(state.trackPanel.horizontalScale,
                                    state.trackPanel.verticalScale);
    m_trackEditorView->centerAt(state.trackPanel.centerTick, state.trackPanel.centerTrackIndex);
    const auto clipEditor = m_bottomPanelView->clipEditorView();
    if (!clipEditor->setRegionVisibility(state.layout.pianoRollVisible,
                                         state.layout.parametersVisible)) {
        return false;
    }
    clipEditor->setViewScale(state.pianoRoll.horizontalScale, state.pianoRoll.verticalScale);
    clipEditor->centerAt(state.pianoRoll.centerTick, state.pianoRoll.centerKeyIndex);
    clipEditor->setEditMode(state.pianoRoll.editMode);
    if (clipEditor->hasActiveSingingClip()) {
        if (!clipEditor->setParameterForeground(state.parameters.foreground) ||
            !clipEditor->setParameterBackground(state.parameters.background) ||
            !clipEditor->setParameterEditMode(state.parameters.editMode) ||
            !clipEditor->setParameterValueViewport(state.parameters.centerRatio,
                                                   state.parameters.verticalScale)) {
            return false;
        }
    }
    editorViewController->setActiveRegion(state.layout.activeRegion);
    if (state.layout.focusedRegion == EditorViewGlobal::Region::None) {
        if (focusedEditorRegion() != EditorViewGlobal::Region::None) {
            if (auto *focused = QApplication::focusWidget())
                focused->clearFocus();
        }
    } else if (!focusEditorRegion(state.layout.focusedRegion)) {
        return false;
    }
    return true;
}

bool MainWindow::resetDocumentScopedViewState() {
    // Document switch: viewports and editor tool state fall back to their defaults,
    // while the panel layout, the active panel page and the region keep their state.
    m_trackEditorView->setViewport(TrackPanelViewState());
    m_bottomPanelView->clipEditorView()->resetDocumentScopedViewState();
    return true;
}

bool MainWindow::centerTrackPanelAt(const double tick, const double trackIndex) {
    return m_trackEditorView->centerAt(tick, trackIndex);
}

bool MainWindow::setTrackPanelScale(const double horizontalScale, const double verticalScale) {
    return m_trackEditorView->setViewScale(horizontalScale, verticalScale);
}

bool MainWindow::setTrackPanelViewport(const TrackPanelViewState &state) {
    return m_trackEditorView->setViewport(state);
}

bool MainWindow::setEditorPanelVisibility(const bool trackPanelVisible,
                                          const bool bottomPanelVisible) {
    if (!trackPanelVisible && !bottomPanelVisible)
        return false;

    if (m_bottomPanelDetached) {
        m_trackEditorView->setVisible(trackPanelVisible);
        // Hide the whole window, not just its content, so no empty frame is
        // left behind when the detached panel is collapsed.
        m_detachedWindow->setVisible(bottomPanelVisible);
        m_bottomPanelView->setVisible(bottomPanelVisible);
    } else {
        // Detached mode controls widget visibility directly. Re-enable both children before
        // applying docked collapse state through splitter sizes.
        m_trackEditorView->setVisible(true);
        m_bottomPanelView->setVisible(true);
        const auto currentSizes = m_splitter->sizes();
        const bool bothCurrentlyVisible =
            currentSizes.size() >= 2 && currentSizes.at(0) > 0 && currentSizes.at(1) > 0;
        if (bothCurrentlyVisible && (!trackPanelVisible || !bottomPanelVisible))
            m_splitterState = m_splitter->saveState();

        if (trackPanelVisible && bottomPanelVisible) {
            if (!bothCurrentlyVisible &&
                (m_splitterState.isEmpty() || !m_splitter->restoreState(m_splitterState))) {
                m_splitter->setSizes({1, 1});
            }
        } else if (trackPanelVisible) {
            m_splitter->setSizes({1, 0});
        } else {
            m_splitter->setSizes({0, 1});
        }
    }

    updatePanelVisibilityState(trackPanelVisible, bottomPanelVisible);
    return true;
}

bool MainWindow::showBottomPanelPage(const QString &pageId) {
    if (!m_bottomPanelView->hasPage(pageId))
        return false;
    if (appStatus->bottomPanelCollapsed) {
        const bool trackPanelVisible = !appStatus->trackPanelCollapsed;
        if (!setEditorPanelVisibility(trackPanelVisible, true))
            return false;
    }
    return m_bottomPanelView->setCurrentPageId(pageId);
}

bool MainWindow::showEditorRegion(const EditorViewGlobal::Region region) {
    if (WindowDialogs::blocks(
            region == EditorViewGlobal::Region::TrackPanel ? this : m_bottomPanelView->window()))
        return false;
    if (region == EditorViewGlobal::Region::TrackPanel) {
        if (appStatus->trackPanelCollapsed &&
            !setEditorPanelVisibility(true, !appStatus->bottomPanelCollapsed)) {
            return false;
        }
        editorViewController->setActiveRegion(region);
        return true;
    }
    if (region != EditorViewGlobal::Region::PianoRoll &&
        region != EditorViewGlobal::Region::Parameters) {
        return false;
    }
    if (!showBottomPanelPage(QStringLiteral("ClipEditor")))
        return false;
    auto *clipEditor = m_bottomPanelView->clipEditorView();
    if (!clipEditor->showRegion(region))
        return false;
    editorViewController->setActiveRegion(region);
    return true;
}

bool MainWindow::focusEditorRegion(const EditorViewGlobal::Region region) {
    if (!showEditorRegion(region))
        return false;
    if (region == EditorViewGlobal::Region::TrackPanel) {
        return m_trackEditorView->focusEditor();
    }
    auto *clipEditor = m_bottomPanelView->clipEditorView();
    return clipEditor->focusRegion(region);
}

bool MainWindow::centerPianoRollAt(const double tick, const double keyIndex) {
    return m_bottomPanelView->clipEditorView()->centerAt(tick, keyIndex);
}

bool MainWindow::setPianoRollScale(const double horizontalScale, const double verticalScale) {
    return m_bottomPanelView->clipEditorView()->setViewScale(horizontalScale, verticalScale);
}

bool MainWindow::setClipEditorTimeViewport(const double centerTick, const double horizontalScale) {
    return m_bottomPanelView->clipEditorView()->setTimeViewport(centerTick, horizontalScale);
}

bool MainWindow::setPianoRollPitchViewport(const double centerKeyIndex,
                                           const double verticalScale) {
    return m_bottomPanelView->clipEditorView()->setPitchViewport(centerKeyIndex, verticalScale);
}

bool MainWindow::setPianoRollEditMode(const EditorViewGlobal::PianoRollEditMode mode) {
    return m_bottomPanelView->clipEditorView()->setEditMode(mode);
}

bool MainWindow::setParameterForeground(const ParamInfo::Name name) {
    auto *clipEditor = m_bottomPanelView->clipEditorView();
    if (!showEditorRegion(EditorViewGlobal::Region::Parameters) ||
        !clipEditor->setParameterForeground(name)) {
        return false;
    }
    focusEditorRegion(EditorViewGlobal::Region::Parameters);
    return true;
}

bool MainWindow::setParameterBackground(const ParamInfo::Name name) {
    auto *clipEditor = m_bottomPanelView->clipEditorView();
    if (!showEditorRegion(EditorViewGlobal::Region::Parameters) ||
        !clipEditor->setParameterBackground(name)) {
        return false;
    }
    focusEditorRegion(EditorViewGlobal::Region::Parameters);
    return true;
}

bool MainWindow::swapParameters() {
    auto *clipEditor = m_bottomPanelView->clipEditorView();
    if (!showEditorRegion(EditorViewGlobal::Region::Parameters) || !clipEditor->swapParameters())
        return false;
    focusEditorRegion(EditorViewGlobal::Region::Parameters);
    return true;
}

bool MainWindow::setParameterEditMode(const EditorViewGlobal::ParameterEditMode mode) {
    auto *clipEditor = m_bottomPanelView->clipEditorView();
    if (!showEditorRegion(EditorViewGlobal::Region::Parameters) ||
        !clipEditor->setParameterEditMode(mode)) {
        return false;
    }
    focusEditorRegion(EditorViewGlobal::Region::Parameters);
    return true;
}

bool MainWindow::setParameterValueViewport(const double centerRatio, const double verticalScale) {
    auto *clipEditor = m_bottomPanelView->clipEditorView();
    if (!showEditorRegion(EditorViewGlobal::Region::Parameters) ||
        !clipEditor->setParameterValueViewport(centerRatio, verticalScale)) {
        return false;
    }
    focusEditorRegion(EditorViewGlobal::Region::Parameters);
    return true;
}

void MainWindow::previewActiveClipTrackColor(const int colorIndex) {
    m_bottomPanelView->clipEditorView()->previewActiveClipTrackColor(colorIndex);
}

HistoryFocusVisibility MainWindow::focusVisibility(const HistoryFocus &focus) const {
    if (focus.kind == HistoryFocusKind::TrackClips) {
        if (appStatus->trackPanelCollapsed)
            return HistoryFocusVisibility::ContextSwitchRequired;
        return m_trackEditorView->focusVisibility(focus);
    }
    if (focus.kind == HistoryFocusKind::PianoRollNotes) {
        if (appStatus->bottomPanelCollapsed ||
            m_bottomPanelView->currentPageId() != QStringLiteral("ClipEditor") ||
            !m_bottomPanelView->clipEditorView()->regionVisible(
                EditorViewGlobal::Region::PianoRoll) ||
            appStatus->activeClipId != focus.containerId) {
            return HistoryFocusVisibility::ContextSwitchRequired;
        }
        return m_bottomPanelView->clipEditorView()->focusVisibility(focus);
    }
    return HistoryFocusVisibility::Unavailable;
}

EditorViewGlobal::Region MainWindow::focusedEditorRegion() const {
    auto *focused = QApplication::focusWidget();
    if (!focused)
        return EditorViewGlobal::Region::None;
    if (focused == m_trackEditorView || m_trackEditorView->isAncestorOf(focused))
        return EditorViewGlobal::Region::TrackPanel;
    return m_bottomPanelView->clipEditorView()->focusedRegion();
}

bool MainWindow::revealFocus(const HistoryFocus &focus) {
    const auto visibility = focusVisibility(focus);
    return navigateToFocus(focus, visibility == HistoryFocusVisibility::ScrollRequired);
}

bool MainWindow::navigateToFocus(const HistoryFocus &focus, const bool animated) {
    if (focus.kind == HistoryFocusKind::TrackClips) {
        if (!showEditorRegion(EditorViewGlobal::Region::TrackPanel) ||
            !m_trackEditorView->revealFocus(focus, animated)) {
            return false;
        }
        focusEditorRegion(EditorViewGlobal::Region::TrackPanel);
        return true;
    }
    if (focus.kind == HistoryFocusKind::PianoRollNotes) {
        if (!appModel->findClipById(focus.containerId))
            return false;
        trackController->setActiveClip(focus.containerId);
        if (!showEditorRegion(EditorViewGlobal::Region::PianoRoll) ||
            !m_bottomPanelView->clipEditorView()->revealFocus(focus, animated)) {
            return false;
        }
        focusEditorRegion(EditorViewGlobal::Region::PianoRoll);
        return true;
    }
    return false;
}

bool MainWindow::finalizeFocus(const HistoryFocus &focus) {
    return navigateToFocus(focus, false);
}

void MainWindow::clearFocusPreview() {
}

void MainWindow::onAllDone() {
    if (m_isCloseRequested) {
        qDebug() << "All background tasks are done, closing the window";
        ShutdownMonitor::instance().setStage(ShutdownMonitor::Stage::BackgroundTasksDone);
        m_isAllDone = true;
        close();
    }
}

void MainWindow::onSplitterMoved(int pos, int index) {
    const auto sizes = m_splitter->sizes();
    if (sizes.size() < 2)
        return;

    if (sizes.at(0) == 0) {
        updatePanelVisibilityState(false, true);
    } else if (sizes.at(1) == 0) {
        updatePanelVisibilityState(true, false);
    } else {
        m_splitterState = m_splitter->saveState();
        updatePanelVisibilityState(true, true);
    }
}

void MainWindow::updatePanelVisibilityState(const bool trackPanelVisible,
                                            const bool bottomPanelVisible) {
    appStatus->trackPanelCollapsed = !trackPanelVisible;
    appStatus->bottomPanelCollapsed = !bottomPanelVisible;
    editorViewController->syncPanelVisibility(trackPanelVisible, bottomPanelVisible,
                                              m_bottomPanelView->panelType());
}

void MainWindow::detachBottomPanel() {
    if (m_bottomPanelDetached)
        return;

    m_bottomPanelDetached = true;
    m_detachSplitterState = m_splitter->saveState();

    // The chrome window is created lazily and kept across detach/attach cycles,
    // just like the log window. It is a true top-level window without a QWidget
    // parent, so MainWindow owns it explicitly. Keeping it alive also means a
    // close request can never delete the object that emitted it.
    if (!m_detachedWindow) {
        m_detachedWindow = std::make_unique<DetachedPanelWindow>(this, m_useNativeFrame);
        connect(m_detachedWindow.get(), &DetachedPanelWindow::reattachRequested, this,
                &MainWindow::attachBottomPanel);

        m_detachedPlacement = std::make_unique<WindowPlacement>(*m_detachedWindow);
        m_detachedPlacement->restoreOrPlace(
            appOptions->window()->detachedPanelGeometry(),
            QSize(960, qMax(m_bottomPanelView->height(), 480)));
    }
    m_detachedWindow->setContent(m_bottomPanelView);
    m_bottomPanelView->titleBar()->setDetached(true);
    m_detachedWindow->setTitleSuffix(m_bottomPanelView->currentPageName());
    m_detachedWindow->show();

    // From here on the active panel belongs to whichever editor window is
    // active. The controller owns that mapping and listens for WindowActivate.
    editorViewController->setPanelWindow(m_trackEditorView, this);
    editorViewController->setPanelWindow(m_bottomPanelView, m_detachedWindow.get());
    editorViewController->activateWindowPanel(m_detachedWindow.get());

    m_bottomPanelView->installEventFilter(this);
}

void MainWindow::attachBottomPanel() {
    if (!m_bottomPanelDetached || !m_detachedWindow)
        return;

    editorViewController->clearPanelWindows();
    m_bottomPanelDetached = false;

    // The window object survives for the next detach, so remember where the user
    // left it. A failure here must not block docking the panel back.
    m_detachedGeometry = m_detachedPlacement->saveGeometry();

    m_bottomPanelView->removeEventFilter(this);
    m_bottomPanelView->titleBar()->setDetached(false);
    m_detachedWindow->hide();
    auto *panel = m_detachedWindow->takeContent();
    Q_ASSERT(panel == m_bottomPanelView);
    m_splitter->insertWidget(1, panel);
    m_splitter->restoreState(m_detachSplitterState);
    m_bottomPanelView->show();

    setEditorPanelVisibility(!appStatus->trackPanelCollapsed, !appStatus->bottomPanelCollapsed);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == windowHandle()) {
        switch (event->type()) {
            case QEvent::MouseMove:
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            case QEvent::MouseButtonDblClick: {
                const auto *mouseEvent = static_cast<QMouseEvent *>(event);
                const QPointF pos = mouseEvent->position();
                // With non-integral DPI factors the window's last logical pixel
                // column never resolves to any child in QWidget::childAt (its
                // float-point rect check stops at width-1), so the frameless
                // title bar buttons lose hover and clicks when a maximized
                // window reaches the screen edge. Re-dispatch such events
                // nudged one physical column to the left when they land on a
                // system button; the clone goes through the regular
                // QWidgetWindow path so Qt maintains all hover/press state.
                if (pos.x() >= width() - 1.0 && m_titleBar->systemButtonAt(pos)) {
                    const QPointF fixedPos(width() - 1.5, pos.y());
                    QMouseEvent fixed(mouseEvent->type(), fixedPos, fixedPos,
                                      mouseEvent->globalPosition(), mouseEvent->button(),
                                      mouseEvent->buttons(), mouseEvent->modifiers(),
                                      mouseEvent->source(), mouseEvent->pointingDevice());
                    fixed.setTimestamp(mouseEvent->timestamp());
                    QCoreApplication::sendEvent(watched, &fixed);
                    return true;
                }
                break;
            }
            default:
                break;
        }
    }
    // A close request can arrive at the panel itself (automation, keyboard
    // shortcuts, tests) as well as at its window. Both mean "dock it back".
    if (watched == m_bottomPanelView && event->type() == QEvent::Close && m_detachedWindow) {
        event->ignore();
        m_detachedWindow->close();
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (!m_documentCloseApproved) {
        event->ignore();
        setWorkflowWindow(this);
        if (auto *manager = DocumentWindowManager::instance()) {
            if (auto *entry = manager->find(AppContext::instance<AppContext>()))
                manager->close(*entry, TerminationSavePolicy::Prompt,
                               DocumentWindowManager::CloseTarget::MainWindow);
            return;
        }
        documentWorkflowController->requestTermination(TerminationMode::Exit);
        return;
    }
    dockPanel();
    if (m_isAllDone) {
        ShutdownMonitor::instance().setStage(ShutdownMonitor::Stage::ClosingWindow);
        if (m_waitDoneDialog)
            m_waitDoneDialog->forceClose();
        if (m_restartRequested)
            restartApp();
        QMainWindow::closeEvent(event);
        if (auto *manager = DocumentWindowManager::instance()) {
            if (manager->keepsRunningWithoutWindows())
                QCoreApplication::exit(0);
            else
                QCoreApplication::quit();
        }
    } else if (m_isCloseRequested) {
        qDebug() << "Waiting for all tasks done...";
        ShutdownMonitor::instance().setStage(ShutdownMonitor::Stage::WaitingForBackgroundTasks);
        event->ignore();
    } else {
        m_isCloseRequested = true;
        // The exit was committed in the terminationApproved handler, so the watchdog
        // is already armed. This call is the idempotent fallback for a close path that
        // never went through the document decision.
        ShutdownMonitor::instance().commit();
        ShutdownMonitor::instance().setStage(ShutdownMonitor::Stage::CloseRequested);
        qDebug() << "Terminating background tasks...";
        m_waitDoneDialog = new TaskDialog(nullptr, false, false, this);
        m_waitDoneDialog->setWindowModality(Qt::ApplicationModal);
        m_waitDoneDialog->setTitle(tr("%1 is exiting...").arg(qApp->applicationDisplayName()));
        m_waitDoneDialog->setMessage(tr("Terminating background tasks..."));

        m_waitDoneDialogDelayTimer.setSingleShot(true);
        m_waitDoneDialogDelayTimer.setInterval(500);
        connect(&m_waitDoneDialogDelayTimer, &QTimer::timeout, this, [this] {
            if (m_waitDoneDialog)
                m_waitDoneDialog->show();
        });
        m_waitDoneDialogDelayTimer.start();

        taskManager->terminateAllTasks();
        auto thread = new QThread;
        taskManager->moveToThread(thread);
        connect(thread, &QThread::started, taskManager, &TaskManager::wait);
        thread->start();
        // Keep the window alive until background tasks have been terminated
        // (TaskManager::allDone -> onAllDone -> close()). Accepting here would
        // close the window and quit the event loop before onAllDone runs, so
        // restartApp() (the "Restart Now" path) would never be reached.
        event->ignore();
    }
}

void MainWindow::updateShutdownBlockReason() {
#ifdef Q_OS_WIN
    const bool onSavePoint = historyManager->isOnSavePoint();
    HWND hwnd = reinterpret_cast<HWND>(this->winId());
    if (onSavePoint) {
        ShutdownBlockReasonDestroy(hwnd);
    } else {
        const QString reason = tr("You have unsaved changes, please save first");
        ShutdownBlockReasonCreate(hwnd, reinterpret_cast<LPCWSTR>(reason.utf16()));
    }
#endif
}

void MainWindow::finishApplicationExit(TerminationMode mode) {
    m_documentCloseApproved = true;
    m_restartRequested = mode == TerminationMode::Restart;
    QTimer::singleShot(0, this, [this] { close(); });
}

void MainWindow::dockPanel() {
    if (m_bottomPanelDetached)
        attachBottomPanel();
    m_workflowWindow = this;
}

QByteArray MainWindow::detachedGeometry() const {
    return m_bottomPanelDetached ? m_detachedPlacement->saveGeometry() : m_detachedGeometry;
}

bool MainWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result) {
#ifdef Q_OS_WIN
    if (eventType == "windows_generic_MSG") {
        MSG *msg = static_cast<MSG *>(message);
        if (msg->message == WM_QUERYENDSESSION) {
            *result = historyManager->isOnSavePoint() ? TRUE : FALSE;
            if (*result == FALSE)
                updateShutdownBlockReason();
            close();
            return true;
        } else if (msg->message == WM_SETTINGCHANGE) {
            const auto changedSetting = reinterpret_cast<LPCWSTR>(msg->lParam);
            if (changedSetting && lstrcmpW(changedSetting, L"ImmersiveColorSet") == 0) {
                qDebug() << "WM_SETTINGCHANGE triggered: ImmersiveColorSet";
                ThemeManager::instance()->onSystemThemeColorChanged();
            }
        }
    }
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::emulateLeaveEvent(QWidget *widget) {
    Q_ASSERT(widget);
    QTimer::singleShot(0, widget, [widget]() {
        const QScreen *screen = widget->screen();
        const QPoint globalPos = QCursor::pos(screen);
        if (!QRect(widget->mapToGlobal(QPoint{0, 0}), widget->size()).contains(globalPos)) {
            QCoreApplication::postEvent(widget, new QEvent(QEvent::Leave));
            if (widget->testAttribute(Qt::WA_Hover)) {
                const QPoint localPos = widget->mapFromGlobal(globalPos);
                const QPoint scenePos = widget->window()->mapFromGlobal(globalPos);
                static constexpr const auto oldPos = QPoint{};
                const Qt::KeyboardModifiers modifiers = QGuiApplication::keyboardModifiers();
                const auto event =
                    new QHoverEvent(QEvent::HoverLeave, scenePos, globalPos, oldPos, modifiers);
                Q_UNUSED(localPos);
                QCoreApplication::postEvent(widget, event);
            }
        }
    });
}

void MainWindow::restartApp() {
    qApp->setProperty("restart", true);
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event) {
    const auto files = ExternalFileClassifier::classifyDrop(event->mimeData()->urls());
    if (files.projects.isEmpty() && files.imports.isEmpty())
        event->ignore();
    else
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event) {
    auto files = ExternalFileClassifier::classifyDrop(event->mimeData()->urls());
    if (files.projectsOnly() && (files.projects.size() == 1 || DocumentWindowManager::instance())) {
        event->acceptProposedAction();
        newOrOpenProject(this, files.projects, AppOptionsGlobal::ProjectWindowMode::CurrentWindow);
        return;
    }
    // The import controller handles mixed batches and media dropped outside the canvas.
    files.imports.append(files.projects);
    if (!files.imports.isEmpty()) {
        event->acceptProposedAction();
        documentImportController->requestImport(files.imports);
    }
}
