#include "MainWindow.h"
#include "AppContext.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/D3D11Prewarm.h"
#include "DocumentWindowManager.h"
#include "Automation/CoreRuntime.h"
#include <lite/GUI/Utils/WindowDialogs.h>

#ifdef Q_OS_WIN
#  include <Windows.h>
#  include <WinUser.h>
#endif

#include "Bootstrap/Restarter.h"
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
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Theme/ThemeLoader.h>
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/ResourceCheck/ResourceCheckDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include <QQuickItem>
#include "UI/Views/Common/QuickInlineTextEdit.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Views/MainTitleBar/ProjectPopupWindow.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/EventDiagFilter.h"
#include "UI/Window/LogWindow.h"

#include <QTimer>
#include "UI/Views/MainTitleBar/ActionButtonsView.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include <lite/GUI/Utils/WindowFrameUtils.h>

#include <QGuiApplication>
#include <QDir>
#include <QFileInfo>
#include <QMouseEvent>
#include <QMimeData>
#include <QProcess>
#include <QShortcut>
#include <QScopeGuard>
#include <QWindow>


#include <algorithm>

#include <cmath>
#include <utility>

MainWindow::MainWindow() {
#ifdef Q_OS_WIN
    const auto backendOverrides = AppEnvironment::GraphicsBackendOverrides::current();
    const bool backendIsD3D11 =
        !qEnvironmentVariableIsSet("QSG_RHI_BACKEND") &&
        qEnvironmentVariable("QT_QUICK_BACKEND").isEmpty() &&
        qEnvironmentVariable("QMLSCENE_DEVICE").isEmpty() &&
        !qEnvironmentVariableIsSet("QT_D3D_ADAPTER_INDEX") &&
        qEnvironmentVariableIntValue("QSG_RHI_PREFER_SOFTWARE_RENDERER") == 0 &&
        qEnvironmentVariableIntValue("QSG_RHI_DEBUG_LAYER") == 0 &&
        (backendOverrides.commandLine
             ? *backendOverrides.commandLine == AppOptionsGlobal::GraphicsBackend::Direct3D11
             : appOptions->appearance()->graphicsBackend ==
                       AppOptionsGlobal::GraphicsBackend::Automatic ||
                   appOptions->appearance()->graphicsBackend ==
                       AppOptionsGlobal::GraphicsBackend::Direct3D11);
    if (backendIsD3D11 && QGuiApplication::platformName() == QStringLiteral("windows"))
        D3D11Prewarm::startForPopups();
#endif
    WindowDialogs::associateProjectWindow(*this, *this);
    m_useNativeFrame = appOptions->appearance()->effectiveUseNativeFrame();
    m_mainMenu = new MainMenuView(this, this);
    auto sections = TitleBarSections::forMainWindow(m_useNativeFrame);
    sections.mainMenu = mainMenuInWindow();
    m_titleBar = new MainTitleBar(m_mainMenu, this, sections);

    auto *filePopup = m_titleBar->titleComboBox()->popupWindow();
    connect(filePopup, &ProjectPopupWindow::newProjectRequested, m_mainMenu->actionNew(),
            &QAction::trigger);
    connect(filePopup, &ProjectPopupWindow::openProjectRequested, m_mainMenu->actionOpen(),
            &QAction::trigger);
    connect(filePopup, &ProjectPopupWindow::recentProjectRequested, m_mainMenu,
            &MainMenuView::openRecentProject);


    auto themeReloadShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F5), this);
    connect(themeReloadShortcut, &QShortcut::activated, this, [this] {
        if (!ThemeManager::instance()->reloadCurrentTheme()) {
            qWarning() << "Failed to reload theme:" << ThemeLoader::lastError();
            Toast::show(tr("Failed to reload theme"));
        } else {
            Toast::show(tr("Theme reloaded"));
        }
    });

    Toast::setPresentationWindow(this);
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
                const auto dialog = new ResourceCheckDialog(missingClipIds, unconfirmedClipIds, this);
                connect(dialog, &QuickFormDialog::finished, dialog, &QObject::deleteLater);
                dialog->show();
                dialog->requestActivate();
            });

    m_trackEditorView = new TrackEditorView(this);
    m_bottomPanelView = new BottomPanelView(this);
    connect(m_bottomPanelView, &BottomPanelView::detachRequested, this,
            &MainWindow::detachBottomPanel);
    connect(m_bottomPanelView, &BottomPanelView::currentPageChanged, this, [this] {
        if (m_detachedWindow)
            m_detachedWindow->setTitleSuffix(m_bottomPanelView->currentPageName());
    });
    updatePanelDetachEnabled();

    setTitleBar(m_titleBar, m_useNativeFrame);
    setTracks(m_trackEditorView);
    setEditor(m_bottomPanelView);
    connect(this, &EditorWorkspaceHost::panelsDragged, this, &MainWindow::updatePanelVisibilityState);
    connect(m_titleBar, &MainTitleBar::minimizeTriggered, this, &QWindow::showMinimized);
    connect(m_titleBar, &MainTitleBar::maximizeTriggered, this, [this](bool maximize) {
        maximize ? showMaximized() : showNormal();
    });
    connect(m_titleBar, &MainTitleBar::closeTriggered, this, &QWindow::close);
    connect(m_titleBar, &MainTitleBar::doubleClicked, this, [this] {
        if (m_useNativeFrame && visibility() != QWindow::FullScreen)
            visibility() == QWindow::Maximized ? showNormal() : showMaximized();
    });
    setMinimumSize(minimumSizeHint());
    editorViewController->setView(this);

    documentWorkflowController->initializeNewDocument();

    connect(undoRedoController, &UndoRedoController::focusNavigationRequested, this,
            [this](const bool undo) {
                Toast::show(undo ? tr("Press Undo again to apply")
                                 : tr("Press Redo again to apply"));
            });
#ifdef Q_OS_WIN
    // Reuse the D3D11 device that was created on a worker thread while the UI
    // was still being assembled. Skip it when the user selected another backend
    // or forced one through the environment.
    if (backendIsD3D11) {
        if (const auto device = D3D11Prewarm::takeDevice(); !device.isNull())
            setGraphicsDevice(device);
    }
#endif
}

MainWindow::~MainWindow() {
    m_titleBar->attachQuickPresentation(nullptr);
    if (m_bottomPanelDetached)
        editorViewController->clearPanelWindows();
    editorViewController->setView(nullptr);
    documentWorkflowController->setUi(nullptr);
    // The editor is destroyed with its current rendering surface.
    m_detachedPlacement.reset();
    m_detachedWindow.reset();
#ifdef Q_OS_WIN
    // winId() would create a new native window after close() destroyed the old one.
    if (handle())
        ShutdownBlockReasonDestroy(reinterpret_cast<HWND>(winId()));
#endif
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
            m_logWindow = std::make_unique<LogWindow>(this);
        if (!m_logWindow->rootObject()) {
            m_logWindow.reset();
            Toast::show(tr("Could not open the log viewer. Check the installation and try again."));
            return;
        }
        m_logWindow->show();
        m_logWindow->raise();
    } else if (m_logWindow) {
        m_logWindow->hide();
    }
}

LogWindow *MainWindow::logWindow() const { return m_logWindow.get(); }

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
    setTitle((document->saved ? QString() : QStringLiteral("● ")) + displayName);
    updateShutdownBlockReason();
}

bool MainWindow::event(QEvent *event) {
    if (event->type() == QEvent::LanguageChange && m_mainMenu) {
        updateWindowTitle();
        QTimer::singleShot(0, this, [this] {
            if (m_detachedWindow)
                m_detachedWindow->setTitleSuffix(m_bottomPanelView->currentPageName());
        });
    }
    return EditorWorkspaceHost::event(event);
}

void MainWindow::openAppOptions(const AppOptionsGlobal::Option option,
                                QWindow *requestingWindow) {
    AppOptionsDialog::showStandaloneDialog(option, requestingWindow ? requestingWindow : this);
}

WindowDialogs::Owner MainWindow::documentWorkflowOwner() {
    return m_workflowWindow && m_workflowWindow->isVisible() ? m_workflowWindow.data() : this;
}

void MainWindow::prepareDocumentWorkflow(QWindow *origin) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    m_workflowWindow = origin ? origin : this;
    // Include pending edits before the workflow checks or snapshots the document.
    if (!documentWorkflowController->busy()) {
        QuickInlineTextEdit::submitActive(m_workflowWindow);
        m_trackEditorView->trackList()->trackModel()->finishEditing();
    }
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
                         documentWorkflowOwner());
    dialog.setProjectModal();
    dialog.addCheckBox(tr("Remember my choice"));
    dialog.addAccentButton(tr("New Window"), static_cast<int>(ProjectWindowMode::NewWindow),
                           DialogCommand::AcceptRole);
    dialog.addButton(tr("Current Window"), static_cast<int>(ProjectWindowMode::CurrentWindow),
                     DialogCommand::ActionRole);
    dialog.addButton(tr("Cancel"), -1, DialogCommand::RejectRole);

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

void MainWindow::newOrOpenProject(QWindow *origin, const QStringList &paths,
                                  std::optional<AppOptionsGlobal::ProjectWindowMode> windowMode) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    auto *manager = DocumentWindowManager::instance();
    if (!manager) {
        prepareDocumentWorkflow(origin);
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

    prepareDocumentWorkflow(origin);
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
    MessageDialog dialog(tr("Warning"), {}, documentWorkflowOwner());
    const auto name = documentWorkflowController->projectName();
    const auto title = tr("Save changes to %1?").arg(name.isEmpty() ? this->title() : name);
    dialog.setHeading(progress.isEmpty() ? title : QStringLiteral("(%1) %2").arg(progress, title));
    if (!applicationModal)
        dialog.setProjectModal();
    dialog.addAccentButton(tr("Save"), int(SaveDecision::Save), DialogCommand::AcceptRole);
    dialog.addButton(tr("Don't save"), int(SaveDecision::Discard), DialogCommand::DestructiveRole);
    dialog.addButton(tr("Cancel"), int(SaveDecision::Cancel), DialogCommand::RejectRole);
    const int result = dialog.exec();
    return result < 0 ? SaveDecision::Cancel : static_cast<SaveDecision>(result);
}

FileConflictDecision MainWindow::askDocumentFileConflict(const QString &path) {
    const auto *manager = DocumentWindowManager::instance();
    MessageDialog dialog(tr("File changed on disk"),
                         tr("The file %1 has changed or was deleted. Overwriting it may discard "
                            "changes made outside the editor.")
                             .arg(QDir::toNativeSeparators(path)),
                         documentWorkflowOwner());
    if (!manager || !manager->terminating())
        dialog.setProjectModal();
    dialog.addAccentButton(tr("Save As..."), int(FileConflictDecision::SaveAs),
                           DialogCommand::AcceptRole);
    dialog.addButton(tr("Overwrite"), int(FileConflictDecision::Overwrite),
                     DialogCommand::DestructiveRole);
    dialog.addButton(tr("Cancel"), int(FileConflictDecision::Cancel), DialogCommand::RejectRole);
    const int result = dialog.exec();
    return result < 0 ? FileConflictDecision::Cancel : static_cast<FileConflictDecision>(result);
}

QString MainWindow::chooseDocumentSavePath(const QString &suggestedPath) {
    const auto *manager = DocumentWindowManager::instance();
    return WindowDialogs::getSaveFileName(
        documentWorkflowOwner(), tr("Save project"), suggestedPath,
        tr("DiffScope Project File (*.dspx)"),
        manager && manager->terminating() ? Qt::ApplicationModal : Qt::WindowModal);
}

bool MainWindow::confirmOpenWithoutPackageMetadata() {
    MessageDialog dialog(tr("Package scan failed"),
                         tr("Singer package metadata is not available. Open the project anyway?"),
                         documentWorkflowOwner());
    dialog.setProjectModal();
    dialog.setHeading(tr("Package scan failed"));
    dialog.addAccentButton(tr("Open Anyway"), 1, DialogCommand::AcceptRole);
    dialog.addButton(tr("Cancel"), 0, DialogCommand::RejectRole);
    return dialog.exec() == 1;
}

void MainWindow::showDocumentWorkflowError(const ProjectOperationError &error) {
    MessageDialog dialog({}, {}, documentWorkflowOwner());
    dialog.setProjectModal();
    dialog.setTitle(tr("Error"));
    dialog.setHeading(error.title);
    dialog.setMessage(error.message);
    dialog.addAccentButton(tr("OK"), 1, DialogCommand::AcceptRole);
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
            if (auto *surface = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow()))
                surface->contentItem()->forceActiveFocus();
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
        setPanelsVisible(trackPanelVisible, false);
        m_detachedWindow->setVisible(bottomPanelVisible);
    } else {
        setPanelsVisible(trackPanelVisible, bottomPanelVisible);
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
    const auto *window = m_bottomPanelDetached && region != EditorViewGlobal::Region::TrackPanel
                             ? static_cast<QWindow *>(m_detachedWindow.get()) : this;
    if (WindowDialogs::blocks(*window))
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
    if (tracksHaveFocus())
        return EditorViewGlobal::Region::TrackPanel;
    const auto *editorWindow = m_bottomPanelDetached ? static_cast<const QWindow *>(m_detachedWindow.get()) : this;
    return QGuiApplication::focusWindow() == editorWindow
               ? m_bottomPanelView->clipEditorView()->focusedRegion()
               : EditorViewGlobal::Region::None;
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

    // Keep the top-level surface alive across docking and subsequent detachment.
    if (!m_detachedWindow) {
        m_detachedWindow = std::make_unique<DetachedPanelWindow>(this, m_useNativeFrame);
        connect(m_detachedWindow.get(), &DetachedPanelWindow::reattachRequested, this,
                &MainWindow::attachBottomPanel);

        m_detachedPlacement = std::make_unique<WindowPlacement>(*m_detachedWindow);
        m_detachedPlacement->restoreOrPlace(
            appOptions->window()->detachedPanelGeometry(),
            QSize(960, qMax(qRound(editorPane()->height()), 480)));
    }
    m_detachedWindow->moveContentFrom(*this);
    m_bottomPanelView->titleBar()->setDetached(true);
    m_detachedWindow->setTitleSuffix(m_bottomPanelView->currentPageName());
    m_detachedWindow->setVisible(true);

    // From here on the active panel belongs to whichever editor window is
    // active. The controller owns that mapping and listens for WindowActivate.
    editorViewController->setPanelWindow(m_trackEditorView, this);
    editorViewController->setPanelWindow(m_bottomPanelView, m_detachedWindow.get());
    editorViewController->activateWindowPanel(m_detachedWindow.get());

}

void MainWindow::attachBottomPanel() {
    if (!m_bottomPanelDetached || !m_detachedWindow)
        return;

    editorViewController->clearPanelWindows();
    m_bottomPanelDetached = false;

    // The window object survives for the next detach, so remember where the user
    // left it. A failure here must not block docking the panel back.
    m_detachedGeometry = m_detachedPlacement->saveGeometry();

    const bool returnActivation = m_detachedWindow->isActive();
    m_bottomPanelView->titleBar()->setDetached(false);
    m_detachedWindow->moveContentTo(*this);
    m_detachedWindow->hide();
    Toast::setPresentationWindow(this);

    setEditorPanelVisibility(!appStatus->trackPanelCollapsed, !appStatus->bottomPanelCollapsed);
    if (returnActivation && isVisible()) {
        raise();
        requestActivate();
    }
    // A native close can finish uncovering this window after the panel has moved.
    QMetaObject::invokeMethod(this, &QQuickWindow::update, Qt::QueuedConnection);
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (!m_documentCloseApproved) {
        event->ignore();
        prepareDocumentWorkflow(this);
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
        QQuickView::closeEvent(event);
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
        m_waitDoneDialogDelayTimer.setSingleShot(true);
        m_waitDoneDialogDelayTimer.setInterval(500);
        connect(&m_waitDoneDialogDelayTimer, &QTimer::timeout, this, [this] {
            if (m_isAllDone)
                return;
            m_waitDoneDialog = std::make_unique<TaskDialog>(nullptr, false, false, this);
            m_waitDoneDialog->setModality(Qt::ApplicationModal);
            m_waitDoneDialog->setHeading(tr("%1 is exiting...").arg(qApp->applicationDisplayName()));
            m_waitDoneDialog->setDescription(tr("Terminating background tasks..."));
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
    return QQuickView::nativeEvent(eventType, message, result);
}

void MainWindow::restartApp() {
    Restarter::requestRestart();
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
