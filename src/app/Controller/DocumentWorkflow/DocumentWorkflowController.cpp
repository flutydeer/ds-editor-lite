#include "DocumentWorkflowController.h"
#include "UI/Window/DocumentWindowManager.h"

#include "DocumentWorkflowPathUtils.h"
#include "IDocumentWorkflowUi.h"
#include "IProjectLoadSession.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/OperationIds.h"
#include "Automation/ProjectAutomationDtos.h"
#include "Bootstrap/ShutdownMonitor.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include <lite/History/HistoryManager.h>
#include "Modules/ProjectFormats/IProjectFormatHandler.h"
#include "Modules/ProjectFormats/ProjectFormatRegistry.h"
#include "UI/Dialogs/Base/ProgressDialog.h"
#include "Utils/ConditionalTransition.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QStandardPaths>
#include <QState>
#include <QStateMachine>
#include <QTimer>

#include <algorithm>
#include <utility>

Q_LOGGING_CATEGORY(logDocumentWorkflow, "document.workflow")

namespace {
    void addGuardedTransition(QState *source, QObject *sender, const char *signal,
                              QAbstractState *target, std::function<bool()> guard) {
        const auto transition = new ConditionalTransition(sender, signal, std::move(guard));
        transition->setTargetState(target);
        source->addTransition(transition);
    }

    Automation::CoreRuntime *automationRuntime() {
        return AppContext::instance<Automation::CoreRuntime>();
    }

    Automation::AutomationResult<Automation::CommandContext> workflowCommitContext(
        Automation::CoreRuntime *runtime, const Automation::DocumentVersion &generationAnchor) {
        if (runtime)
            return runtime->documentWorkflowCommitContext(generationAnchor);
        return Automation::AutomationError{
            .code = Automation::AutomationErrorCode::InternalError,
            .message = QStringLiteral("Automation runtime is unavailable"),
        };
    }

    void logWorkflowFailure(const quint64 requestId, const QLatin1StringView fallbackOperation,
                            const Automation::AutomationError &error) {
        const auto operation =
            error.operationId.isEmpty() ? fallbackOperation.toString() : error.operationId;
        const auto expectedRevision = error.expectedRevision
                                          ? QString::number(*error.expectedRevision)
                                          : QStringLiteral("n/a");
        const auto actualRevision = error.actualRevision ? QString::number(*error.actualRevision)
                                                         : QStringLiteral("n/a");
        qCWarning(logDocumentWorkflow).nospace()
            << "commit_failed operation='" << operation << "' request_id=" << requestId
            << " error_code='" << Automation::errorCodeName(error.code)
            << "' expected_revision=" << expectedRevision
            << " actual_revision=" << actualRevision;
    }
}

DocumentWorkflowController::DocumentWorkflowController(QObject *parent)
    : QObject(parent),
      m_lastProjectFolder(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)) {
    initializeStateMachine();
}

DocumentWorkflowController::~DocumentWorkflowController() {
    closeProgressDialog();
    cleanSession();
}

LITE_SINGLETON_IMPLEMENT_INSTANCE(DocumentWorkflowController)

void DocumentWorkflowController::setUi(IDocumentWorkflowUi *ui) {
    m_ui = ui;
}

void DocumentWorkflowController::initializeNewDocument() {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    AppModel newModel;
    newModel.newProject();
    const auto data = newModel.takeProjectData();
    const auto draft = Automation::documentDraftDto(data, LoopSettings());
    const auto context = runtime->documentWorkflowCommitContext(runtime->documentVersion());
    if (!context)
        return;
    runtime->documents().commitNewDocument(context.get(), draft);
}

void DocumentWorkflowController::handleDocumentCommitted(const Automation::DocumentCommitInfo &info,
                                                         const bool recentFilesChanged) {
    if (!info.sourcePath.isEmpty())
        m_lastProjectFolder = QFileInfo(info.sourcePath).absolutePath();
    if (info.previous.documentId != info.current.document.documentId) {
        if (auto *runtime = automationRuntime(); runtime && runtime->windowId()) {
            // Model replacement rejects view-originated selection updates while Replacing.
            // Clear the old selection after the new document becomes Active.
            const Automation::GuiDocumentCommandContext context{
                .documentId = info.current.document.documentId,
                .expectedRevision = info.current.document.revision,
                .windowId = *runtime->windowId(),
                .source = info.source,
                .clientId = info.clientId,
            };
            const auto cleared =
                runtime->facade().clearTrackPanelSelection(context, true, true, false);
            if (!cleared)
                qCWarning(logDocumentWorkflow)
                    << "Failed to clear previous document selection:" << cleared.getError().message;
        }
        activateFirstClip({}, info.source, info.clientId, true);
    }
    emit documentIdentityChanged();
    if (recentFilesChanged)
        emit recentProjectFilesChanged(recentProjectFiles());
}

void DocumentWorkflowController::requestNew() {
    begin(DocumentOperation::New);
}

void DocumentWorkflowController::requestOpen(const QString &path) {
    begin(DocumentOperation::Open, path);
}

void DocumentWorkflowController::requestRestore(const AutoRecover::RecoveryCandidate &candidate) {
    begin(DocumentOperation::Restore, AutoRecover::contentPath(candidate.metadata.backupId),
          candidate);
}

void DocumentWorkflowController::requestImport(const QString &path) {
    begin(DocumentOperation::Import, path);
}

void DocumentWorkflowController::requestSave() {
    begin(DocumentOperation::Save);
}

void DocumentWorkflowController::requestSaveAs() {
    begin(DocumentOperation::SaveAs);
}

TerminationRequestResult
    DocumentWorkflowController::requestTermination(const TerminationMode mode,
                                                   const TerminationSavePolicy savePolicy) {
    if (auto *manager = DocumentWindowManager::instance())
        return manager->terminate(mode, savePolicy);
    // The host is already exiting after a committed shutdown, so a repeated request
    // is satisfied rather than started again: starting a workflow here would show a
    // busy error to a user who already agreed to close.
    if (shutdownCommitted())
        return TerminationRequestResult::Accepted;
    if (m_busy) {
        if (savePolicy != TerminationSavePolicy::Prompt)
            return TerminationRequestResult::Busy;
        if (m_session) {
            m_terminationAfterCancellation = mode;
            closeProgressDialog();
            emit cancelSessionRequested();
        } else {
            rejectBusyRequest();
            return TerminationRequestResult::Busy;
        }
        return TerminationRequestResult::Accepted;
    }

    if (savePolicy == TerminationSavePolicy::RejectUnsaved &&
        !historyManager->isOnSavePoint()) {
        return TerminationRequestResult::UnsavedChanges;
    }

    m_pending = {};
    m_pending.requestId = ++m_nextRequestId;
    if (auto *runtime = automationRuntime()) {
        m_pending.generationAnchor = runtime->documentVersion();
        runtime->setDocumentBusy(m_pending.generationAnchor.documentId, true);
    }
    m_pending.termination = mode;
    m_skipSaveGuard = savePolicy != TerminationSavePolicy::Prompt;
    m_busy = true;
    emit busyChanged(true);
    emit beginRequested();
    return TerminationRequestResult::Accepted;
}

void DocumentWorkflowController::cancelCurrentOperation() {
    if (!m_busy || !m_session)
        return;
    closeProgressDialog();
    emit cancelSessionRequested();
}

void DocumentWorkflowController::setDecisionPending(bool pending) {
    auto *runtime = automationRuntime();
    runtime->setDocumentBusy(runtime->documentVersion().documentId, pending);
    m_busy = pending;
    emit busyChanged(pending);
}

void DocumentWorkflowController::commitShutdown() {
    // Arm the process watchdog first. The exit decision is final at this point, so
    // the absolute budget has to start before the next synchronous log, dialog or
    // wait can take the main thread.
    ShutdownMonitor::instance().commit();
    if (auto *runtime = automationRuntime())
        runtime->commitShutdown();
}

bool DocumentWorkflowController::shutdownCommitted() const {
    const auto *runtime = automationRuntime();
    return runtime && runtime->shutdownCommitted();
}

bool DocumentWorkflowController::busy() const {
    return m_busy;
}

std::optional<Automation::DocumentSnapshotDto>
    DocumentWorkflowController::documentSnapshot() const {
    auto *runtime = automationRuntime();
    if (!runtime)
        return std::nullopt;
    const auto document = runtime->documents().getDocument(runtime->documentVersion().documentId);
    return document ? std::optional(document.get()) : std::nullopt;
}

QString DocumentWorkflowController::projectPath() const {
    const auto document = documentSnapshot();
    return document ? document->path : QString();
}

QString DocumentWorkflowController::projectName() const {
    const auto document = documentSnapshot();
    if (!document || (document->path.isEmpty() && document->projectName.isEmpty()))
        return m_windowNumber > 0 ? tr("New Project %1").arg(m_windowNumber) : tr("New Project");
    return document->projectName;
}

QString DocumentWorkflowController::lastProjectFolder() const {
    return m_lastProjectFolder;
}

QStringList DocumentWorkflowController::recentProjectFiles() const {
    auto *runtime = automationRuntime();
    if (!runtime)
        return {};
    const auto result = runtime->settings().getRecentProjectFiles();
    return result ? result.get() : QStringList{};
}

void DocumentWorkflowController::clearRecentProjectFiles() {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const auto result = runtime->settings().clearRecentProjectFiles({});
    if (result && result.get().changed)
        emit recentProjectFilesChanged({});
}

void DocumentWorkflowController::removeRecentProjectFile(const QString &filePath) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const auto normalizedPath = DocumentWorkflowPathUtils::normalizedProjectPath(filePath);
    const auto result = runtime->settings().removeRecentProjectFile({}, normalizedPath);
    if (result && result.get().changed)
        emit recentProjectFilesChanged(recentProjectFiles());
}

void DocumentWorkflowController::initializeStateMachine() {
    m_machine = new QStateMachine(this);
    m_idleState = new QState(m_machine);
    m_validatingState = new QState(m_machine);
    m_awaitingSaveDecisionState = new QState(m_machine);
    m_awaitingSavePathState = new QState(m_machine);
    m_savingState = new QState(m_machine);
    m_startingSessionState = new QState(m_machine);
    m_runningSessionState = new QState(m_machine);
    m_committingState = new QState(m_machine);
    m_cancelingSessionState = new QState(m_machine);
    m_failedState = new QState(m_machine);

    m_machine->setInitialState(m_idleState);
    m_idleState->addTransition(this, &DocumentWorkflowController::beginRequested,
                               m_validatingState);

    addGuardedTransition(
        m_validatingState, this, SIGNAL(validationCompleted()), m_awaitingSaveDecisionState,
        [this] { return m_validationResult == ValidationResult::AwaitSaveDecision; });
    addGuardedTransition(m_validatingState, this, SIGNAL(validationCompleted()),
                         m_awaitingSavePathState,
                         [this] { return m_validationResult == ValidationResult::AwaitSavePath; });
    addGuardedTransition(m_validatingState, this, SIGNAL(validationCompleted()), m_savingState,
                         [this] { return m_validationResult == ValidationResult::Save; });
    addGuardedTransition(m_validatingState, this, SIGNAL(validationCompleted()),
                         m_startingSessionState,
                         [this] { return m_validationResult == ValidationResult::StartSession; });
    addGuardedTransition(m_validatingState, this, SIGNAL(validationCompleted()), m_committingState,
                         [this] { return m_validationResult == ValidationResult::Commit; });
    addGuardedTransition(m_validatingState, this, SIGNAL(validationCompleted()), m_idleState,
                         [this] { return m_validationResult == ValidationResult::Finish; });
    addGuardedTransition(m_validatingState, this, SIGNAL(validationCompleted()), m_failedState,
                         [this] { return m_validationResult == ValidationResult::Fail; });

    addGuardedTransition(m_awaitingSaveDecisionState, this, SIGNAL(saveDecisionCompleted()),
                         m_validatingState, [this] {
                             return m_saveDecisionResult == SaveDecisionResult::SaveWithPath &&
                                    m_saveResult == SaveResult::SucceededAndResume;
                         });
    addGuardedTransition(m_awaitingSaveDecisionState, this, SIGNAL(saveDecisionCompleted()),
                         m_idleState, [this] {
                             return m_saveDecisionResult == SaveDecisionResult::SaveWithPath &&
                                    m_saveResult == SaveResult::FailedAndResume;
                         });
    addGuardedTransition(
        m_awaitingSaveDecisionState, this, SIGNAL(saveDecisionCompleted()), m_awaitingSavePathState,
        [this] { return m_saveDecisionResult == SaveDecisionResult::SaveWithoutPath; });
    addGuardedTransition(m_awaitingSaveDecisionState, this, SIGNAL(saveDecisionCompleted()),
                         m_validatingState,
                         [this] { return m_saveDecisionResult == SaveDecisionResult::Discard; });
    addGuardedTransition(m_awaitingSaveDecisionState, this, SIGNAL(saveDecisionCompleted()),
                         m_idleState,
                         [this] { return m_saveDecisionResult == SaveDecisionResult::Cancel; });

    addGuardedTransition(m_awaitingSavePathState, this, SIGNAL(savePathSelectionCompleted()),
                         m_validatingState, [this] {
                             return m_savePathResult == SavePathResult::Selected &&
                                    m_saveResult == SaveResult::SucceededAndResume;
                         });
    addGuardedTransition(m_awaitingSavePathState, this, SIGNAL(savePathSelectionCompleted()),
                         m_idleState, [this] {
                             return m_savePathResult == SavePathResult::Selected &&
                                    m_saveResult == SaveResult::SucceededAndFinish;
                         });
    addGuardedTransition(m_awaitingSavePathState, this, SIGNAL(savePathSelectionCompleted()),
                         m_idleState, [this] {
                             return m_savePathResult == SavePathResult::Selected &&
                                    m_saveResult == SaveResult::FailedAndResume;
                         });
    addGuardedTransition(m_awaitingSavePathState, this, SIGNAL(savePathSelectionCompleted()),
                         m_failedState, [this] {
                             return m_savePathResult == SavePathResult::Selected &&
                                    m_saveResult == SaveResult::Failed;
                         });
    addGuardedTransition(m_awaitingSavePathState, this, SIGNAL(savePathSelectionCompleted()),
                         m_idleState,
                         [this] { return m_savePathResult == SavePathResult::Canceled; });

    addGuardedTransition(m_savingState, this, SIGNAL(saveCompleted()), m_validatingState,
                         [this] { return m_saveResult == SaveResult::SucceededAndResume; });
    addGuardedTransition(m_savingState, this, SIGNAL(saveCompleted()), m_idleState,
                         [this] { return m_saveResult == SaveResult::SucceededAndFinish; });
    addGuardedTransition(m_savingState, this, SIGNAL(saveCompleted()), m_awaitingSaveDecisionState,
                         [this] { return m_saveResult == SaveResult::FailedAndResume; });
    addGuardedTransition(m_savingState, this, SIGNAL(saveCompleted()), m_failedState,
                         [this] { return m_saveResult == SaveResult::Failed; });

    m_startingSessionState->addTransition(this, &DocumentWorkflowController::sessionStarted,
                                          m_runningSessionState);
    m_startingSessionState->addTransition(this, &DocumentWorkflowController::operationFailed,
                                          m_failedState);
    m_runningSessionState->addTransition(this, &DocumentWorkflowController::sessionReadyEvent,
                                         m_committingState);
    m_runningSessionState->addTransition(this, &DocumentWorkflowController::sessionFailedEvent,
                                         m_failedState);
    m_runningSessionState->addTransition(this, &DocumentWorkflowController::sessionCanceledEvent,
                                         m_idleState);
    m_runningSessionState->addTransition(this, &DocumentWorkflowController::cancelSessionRequested,
                                         m_cancelingSessionState);
    addGuardedTransition(m_cancelingSessionState, this, SIGNAL(sessionCanceledEvent()),
                         m_validatingState, [this] { return m_pending.termination.has_value(); });
    addGuardedTransition(m_cancelingSessionState, this, SIGNAL(sessionCanceledEvent()), m_idleState,
                         [this] { return !m_pending.termination.has_value(); });
    m_cancelingSessionState->addTransition(this, &DocumentWorkflowController::sessionFailedEvent,
                                           m_failedState);

    m_committingState->addTransition(this, &DocumentWorkflowController::commitFinished,
                                     m_idleState);
    m_committingState->addTransition(
        this, &DocumentWorkflowController::commitRevalidationRequired, m_validatingState);
    m_committingState->addTransition(this, &DocumentWorkflowController::operationFailed,
                                     m_failedState);
    m_failedState->addTransition(this, &DocumentWorkflowController::failureHandled, m_idleState);

    connect(m_idleState, &QState::entered, this, &DocumentWorkflowController::enterIdle);
    connect(m_validatingState, &QState::entered, this,
            &DocumentWorkflowController::validatePendingRequest);
    connect(m_awaitingSaveDecisionState, &QState::entered, this,
            &DocumentWorkflowController::askSaveDecision);
    connect(m_awaitingSavePathState, &QState::entered, this,
            &DocumentWorkflowController::askSavePath);
    connect(m_savingState, &QState::entered, this, &DocumentWorkflowController::performSave);
    connect(m_startingSessionState, &QState::entered, this,
            &DocumentWorkflowController::createSession);
    connect(m_runningSessionState, &QState::entered, this,
            &DocumentWorkflowController::startSession);
    connect(m_committingState, &QState::entered, this,
            &DocumentWorkflowController::commitPreparedProject);
    connect(m_cancelingSessionState, &QState::entered, this, [this] {
        if (m_session)
            m_session->cancel();
        else
            emit sessionCanceledEvent();
    });
    connect(m_failedState, &QState::entered, this, &DocumentWorkflowController::enterFailed);
    m_machine->start();
}

void DocumentWorkflowController::begin(const DocumentOperation operation, const QString &filePath,
                                       const AutoRecover::RecoveryCandidate &restore) {
    if (!m_machine->isRunning()) {
        QTimer::singleShot(
            0, this, [this, operation, filePath, restore] { begin(operation, filePath, restore); });
        return;
    }
    // Once the host has committed the exit, no new document decision may start: it
    // would hand out a workflow lease and reopen a document that is already frozen.
    // Queued external open requests and menu actions both end up here.
    if (shutdownCommitted())
        return;
    if (m_busy) {
        rejectBusyRequest();
        return;
    }
    m_pending = {};
    m_pending.requestId = ++m_nextRequestId;
    if (auto *runtime = automationRuntime()) {
        m_pending.generationAnchor = runtime->documentVersion();
        runtime->setDocumentBusy(m_pending.generationAnchor.documentId, true);
    }
    m_pending.operation = operation;
    m_pending.filePath = filePath;
    m_pending.restore = restore;
    m_busy = true;
    emit busyChanged(true);
    emit beginRequested();
}

void DocumentWorkflowController::validatePendingRequest() {
    const bool hasPreparedProject = !std::holds_alternative<std::monostate>(m_prepared);
    if (!hasPreparedProject && (m_pending.operation == DocumentOperation::Open ||
                                m_pending.operation == DocumentOperation::Import ||
                                m_pending.operation == DocumentOperation::Restore)) {
        if (!QFile::exists(m_pending.filePath)) {
            m_error = {tr("File not found"), tr("File does not exist: %1").arg(m_pending.filePath)};
            m_validationResult = ValidationResult::Fail;
            emit validationCompleted();
            return;
        }
        const auto suffix = QFileInfo(m_pending.filePath).suffix().toLower();
        bool supported = false;
        if (m_pending.operation != DocumentOperation::Import) {
            const auto handler = projectFormatRegistry->resolveByPath(m_pending.filePath);
            supported = handler != nullptr && handler->descriptor().canOpen;
        } else {
            const auto handler = projectFormatRegistry->resolveByPath(m_pending.filePath);
            supported = handler != nullptr && handler->descriptor().canImport;
        }
        if (!supported) {
            m_error = {tr("Unsupported file"), tr("Unrecognized file format: %1").arg(suffix)};
            m_validationResult = ValidationResult::Fail;
            emit validationCompleted();
            return;
        }
    }

    const bool needsGuard = m_pending.termination.has_value() ||
                            m_pending.operation == DocumentOperation::New ||
                            m_pending.operation == DocumentOperation::Open ||
                            m_pending.operation == DocumentOperation::Restore;
    if (needsGuard && !m_skipSaveGuard) {
        auto *runtime = automationRuntime();
        const auto context = workflowCommitContext(runtime, m_pending.generationAnchor);
        if (!context) {
            auto operationId = Automation::OperationIds::documents::commit_open;
            if (m_pending.operation == DocumentOperation::New)
                operationId = Automation::OperationIds::documents::commit_new;
            else if (m_pending.termination == TerminationMode::Exit)
                operationId = Automation::OperationIds::application::request_exit;
            else if (m_pending.termination == TerminationMode::Restart)
                operationId = Automation::OperationIds::application::request_restart;
            logWorkflowFailure(m_pending.requestId, operationId, context.getError());
            m_error = {tr("Failed to apply project"), context.getError().message};
            m_validationResult = ValidationResult::Fail;
            emit validationCompleted();
            return;
        }

        const auto current = context.get().expected;
        if (!m_pending.revisionGuard.ensureApproved(current,
                                                    historyManager->isOnSavePoint())) {
            m_resumeAfterSave = true;
            m_validationResult = ValidationResult::AwaitSaveDecision;
            emit validationCompleted();
            return;
        }
    }

    m_skipSaveGuard = false;
    if (m_pending.termination) {
        emit terminationApproved(*m_pending.termination);
        m_validationResult = ValidationResult::Finish;
    } else if (m_pending.operation == DocumentOperation::Save) {
        m_resumeAfterSave = false;
        if (projectPath().isEmpty())
            m_validationResult = ValidationResult::AwaitSavePath;
        else {
            m_savePath = projectPath();
            m_validationResult = ValidationResult::Save;
        }
    } else if (m_pending.operation == DocumentOperation::SaveAs) {
        m_resumeAfterSave = false;
        m_validationResult = ValidationResult::AwaitSavePath;
    } else if (m_pending.operation == DocumentOperation::New) {
        if (std::holds_alternative<std::monostate>(m_prepared))
            prepareNewProject();
        m_validationResult = ValidationResult::Commit;
    } else if (!std::holds_alternative<std::monostate>(m_prepared)) {
        m_validationResult = ValidationResult::Commit;
    } else {
        m_validationResult = ValidationResult::StartSession;
    }
    emit validationCompleted();
}

void DocumentWorkflowController::askSaveDecision() {
    if (!m_ui) {
        m_saveDecisionResult = SaveDecisionResult::Cancel;
        emit saveDecisionCompleted();
        return;
    }
    switch (m_ui->askDocumentSaveDecision()) {
        case SaveDecision::Save:
            if (projectPath().isEmpty())
                m_saveDecisionResult = SaveDecisionResult::SaveWithoutPath;
            else {
                m_savePath = projectPath();
                m_saveDecisionResult = SaveDecisionResult::SaveWithPath;
                attemptSave();
            }
            break;
        case SaveDecision::Discard:
            if (auto *runtime = automationRuntime()) {
                const auto context =
                    workflowCommitContext(runtime, m_pending.generationAnchor);
                if (context)
                    m_pending.revisionGuard.approve(context.get().expected);
            }
            m_saveDecisionResult = SaveDecisionResult::Discard;
            break;
        case SaveDecision::Cancel:
            m_saveDecisionResult = SaveDecisionResult::Cancel;
            break;
    }
    emit saveDecisionCompleted();
}

void DocumentWorkflowController::askSavePath() {
    if (!m_ui) {
        m_savePathResult = SavePathResult::Canceled;
        emit savePathSelectionCompleted();
        return;
    }
    m_savePath = m_ui->chooseDocumentSavePath(suggestedSavePath());
    m_savePathResult = m_savePath.isEmpty() ? SavePathResult::Canceled : SavePathResult::Selected;
    if (m_savePathResult == SavePathResult::Selected)
        attemptSave();
    emit savePathSelectionCompleted();
}

Automation::AutomationResult<bool> DocumentWorkflowController::saveWithConflictResolution(
    const Automation::CommandContext &context, QString path) {
    auto &documents = automationRuntime()->documents();
    std::optional<FileSystem::FileVersion> confirmed;
    while (!path.isEmpty()) {
        const auto result = documents.saveDocument(context, path, true, confirmed);
        if (result)
            return true;
        const auto &error = result.getError();
        if (!m_ui || error.code != Automation::AutomationErrorCode::OverwriteDenied ||
            error.fieldPath != QStringLiteral("overwrite_policy"))
            return error;
        // Only the version visible when the prompt opened can be overwritten by this answer.
        const auto version = FileSystem::FileVersion::read(path);
        if (!version.known())
            return error;
        switch (m_ui->askDocumentFileConflict(path)) {
            case FileConflictDecision::Cancel:
                return false;
            case FileConflictDecision::SaveAs:
                path = m_ui->chooseDocumentSavePath(suggestedSavePath());
                confirmed.reset();
                break;
            case FileConflictDecision::Overwrite:
                confirmed = version;
                break;
        }
    }
    return false;
}

void DocumentWorkflowController::attemptSave() {
    auto *runtime = automationRuntime();
    const auto context = workflowCommitContext(runtime, m_pending.generationAnchor);
    const auto result = context ? saveWithConflictResolution(context.get(), m_savePath)
                                : Automation::AutomationResult<bool>(context.getError());
    if (result && result.get()) {
        if (m_resumeAfterSave)
            m_pending.revisionGuard.approve(context.get().expected);
        if (m_resumeAfterSave) {
            m_saveResult = SaveResult::SucceededAndResume;
        } else {
            m_saveResult = SaveResult::SucceededAndFinish;
        }
    } else if (result) {
        m_error = {};
        m_saveResult = m_resumeAfterSave ? SaveResult::FailedAndResume : SaveResult::Failed;
    } else {
        logWorkflowFailure(m_pending.requestId, Automation::OperationIds::documents::save,
                           result.getError());
        m_error = {tr("Failed to save project"), result.getError().message};
        if (m_resumeAfterSave && m_ui)
            m_ui->showDocumentWorkflowError(m_error);
        if (m_resumeAfterSave)
            m_saveResult = SaveResult::FailedAndResume;
        else
            m_saveResult = SaveResult::Failed;
    }
}

void DocumentWorkflowController::performSave() {
    attemptSave();
    emit saveCompleted();
}

void DocumentWorkflowController::createSession() {
    const auto purpose = m_pending.operation == DocumentOperation::Import
                             ? ProjectLoadPurpose::Import
                             : ProjectLoadPurpose::Open;
    if (const auto handler = projectFormatRegistry->resolveByPath(m_pending.filePath)) {
        ProjectLoadRequest request{m_pending.filePath, purpose, m_pending.requestId};
        m_session = handler->createSession(request, m_ui, this);
        if (m_session && m_ui)
            m_session->setDialogParent(m_ui->documentWorkflowOwner());
    }
    if (!m_session) {
        m_error = {tr("Unsupported file"), tr("This operation is not supported.")};
        emit operationFailed();
        return;
    }

    const auto session = m_session;
    connect(session, &IProjectLoadSession::progressChanged, this,
            [this, session](const ProjectLoadProgress &progress) {
                if (session == m_session && session->requestId() == m_pending.requestId)
                    ensureProgressDialog(progress);
            });
    connect(session, &IProjectLoadSession::ready, this,
            [this, session] { handleSessionReady(session); });
    connect(session, &IProjectLoadSession::failed, this,
            [this, session](const ProjectOperationError &error) {
                handleSessionFailed(session, error);
            });
    connect(session, &IProjectLoadSession::canceled, this,
            [this, session] { handleSessionCanceled(session); });
    emit sessionStarted();
}

void DocumentWorkflowController::startSession() {
    const auto session = m_session;
    QTimer::singleShot(0, this, [this, session] {
        if (session == m_session)
            session->start();
    });
}

void DocumentWorkflowController::commitPreparedProject() {
    auto *runtime = automationRuntime();
    const auto context = workflowCommitContext(runtime, m_pending.generationAnchor);
    auto operationId = Automation::OperationIds::documents::commit_open;
    if (std::holds_alternative<AppendProjectPayload>(m_prepared))
        operationId = Automation::OperationIds::documents::commit_import;
    else if (m_pending.operation == DocumentOperation::New)
        operationId = Automation::OperationIds::documents::commit_new;
    if (!context) {
        logWorkflowFailure(m_pending.requestId, operationId, context.getError());
        m_error = {tr("Failed to apply project"), context.getError().message};
        emit operationFailed();
        return;
    }

    if (std::holds_alternative<ReplaceProjectPayload>(m_prepared) &&
        !m_pending.revisionGuard.approves(context.get().expected)) {
        closeProgressDialog();
        emit commitRevalidationRequired();
        return;
    }

    if (m_progressDialog) {
        m_progressDialog->setCancellationEnabled(false);
        m_progressDialog->setDescription(tr("Applying project..."));
        m_progressDialog->setProgressIndeterminate(true);
    }

    bool committed = false;
    if (auto payload = std::get_if<ReplaceProjectPayload>(&m_prepared)) {
        committed = commitReplace(std::move(*payload), context.get());
    } else if (auto payload = std::get_if<AppendProjectPayload>(&m_prepared)) {
        committed = commitAppend(std::move(*payload), context.get());
    } else {
        m_error = {tr("Failed to apply project"), tr("The prepared project is empty.")};
    }
    if (committed)
        emit commitFinished();
    else
        emit operationFailed();
}

void DocumentWorkflowController::enterIdle() {
    const auto owner = m_pending.generationAnchor.documentId;
    closeProgressDialog();
    cleanSession();
    m_pending = {};
    m_prepared = {};
    m_error = {};
    m_savePath.clear();
    m_terminationAfterCancellation.reset();
    m_skipSaveGuard = false;
    m_resumeAfterSave = false;
    if (auto *runtime = automationRuntime())
        runtime->setDocumentBusy(owner, false);
    if (m_busy) {
        m_busy = false;
        emit busyChanged(false);
    }
}

void DocumentWorkflowController::enterFailed() {
    closeProgressDialog();
    cleanSession();
    if (m_ui && !m_error.message.isEmpty())
        m_ui->showDocumentWorkflowError(m_error);
    QTimer::singleShot(0, this, [this] { emit failureHandled(); });
}

void DocumentWorkflowController::cleanSession() {
    if (!m_session)
        return;
    const auto session = m_session;
    m_session = nullptr;
    session->deleteLater();
}

void DocumentWorkflowController::ensureProgressDialog(const ProjectLoadProgress &progress) {
    if (!m_progressDialog) {
        m_progressDialog =
            new ProgressDialog(true, false, m_ui ? m_ui->documentWorkflowOwner() : nullptr);
        if (!m_progressDialog->sceneReady()) {
            m_progressDialog->showSceneError();
            return;
        }
        connect(m_progressDialog, &ProgressDialog::canceled, this,
                &DocumentWorkflowController::cancelCurrentOperation);
    }
    if (!m_progressDialog->sceneReady())
        return;
    m_progressDialog->setHeading(progress.title);
    m_progressDialog->setDescription(progress.message);
    m_progressDialog->setProgress(progress.minimum, progress.maximum, progress.value,
                                  progress.indeterminate);
    if (!m_progressDialog->isVisible())
        m_progressDialog->show();
}

void DocumentWorkflowController::closeProgressDialog() {
    if (!m_progressDialog)
        return;
    const auto dialog = m_progressDialog;
    m_progressDialog = nullptr;
    dialog->forceClose();
    dialog->deleteLater();
}

void DocumentWorkflowController::handleSessionReady(IProjectLoadSession *session) {
    if (session != m_session || session->requestId() != m_pending.requestId)
        return;
    m_prepared = session->takeResult();
    emit sessionReadyEvent();
}

void DocumentWorkflowController::handleSessionFailed(IProjectLoadSession *session,
                                                     const ProjectOperationError &error) {
    if (session != m_session || session->requestId() != m_pending.requestId)
        return;
    m_error = error;
    emit sessionFailedEvent();
}

void DocumentWorkflowController::handleSessionCanceled(IProjectLoadSession *session) {
    if (session != m_session || session->requestId() != m_pending.requestId)
        return;
    if (m_terminationAfterCancellation) {
        const auto generationAnchor = m_pending.generationAnchor;
        m_pending = {};
        m_pending.requestId = ++m_nextRequestId;
        m_pending.generationAnchor = generationAnchor;
        m_pending.termination = *m_terminationAfterCancellation;
        m_terminationAfterCancellation.reset();
        m_skipSaveGuard = false;
    }
    emit sessionCanceledEvent();
}

void DocumentWorkflowController::prepareNewProject() {
    AppModel newModel;
    newModel.newProject();
    ReplaceProjectPayload payload;
    payload.model = newModel.takeProjectData();
    payload.loopSettings = LoopSettings();
    payload.sourceKind = ProjectSourceKind::Foreign;
    m_prepared = std::move(payload);
}

bool DocumentWorkflowController::commitReplace(ReplaceProjectPayload &&payload,
                                               const Automation::CommandContext &context) {
    auto *runtime = automationRuntime();
    const bool isNew = m_pending.operation == DocumentOperation::New;
    const bool isRestore = m_pending.operation == DocumentOperation::Restore;
    const auto operationId = isNew ? Automation::OperationIds::documents::commit_new
                                   : Automation::OperationIds::documents::commit_open;
    // A restored document keeps its recorded identity instead of the backup file's path, and it
    // starts off its save point so the next save publishes the recovered content.
    auto version = payload.sourceVersion;
    const bool native = payload.sourceKind == ProjectSourceKind::Native;
    const bool saved = !isRestore && (isNew || native);
    const auto path = isRestore ? AutoRecover::restorablePath(m_pending.restore, &version)
                                : (native ? payload.sourcePath : QString());
    const auto name =
        isRestore ? m_pending.restore.metadata.projectName
                  : (native ? QFileInfo(payload.sourcePath).fileName() : payload.displayName);
    const auto sourcePath = isRestore ? path : payload.sourcePath;
    if (isRestore) {
        // The loader anchored audio references on the backup folder. The content was encoded
        // against the original project folder, so restore that anchor before the model is
        // committed, otherwise the next save rewrites every relative audio path from the wrong
        // directory.
        const auto referenceDirectory =
            QFileInfo(m_pending.restore.metadata.originalPath).absolutePath();
        for (const auto &track : payload.model.tracks) {
            for (auto *clip : track->clips()) {
                if (auto *audio = qobject_cast<AudioClip *>(clip))
                    audio->setReferenceDirectory(referenceDirectory);
            }
        }
    }
    const auto draft = Automation::documentDraftDto(payload.model, payload.loopSettings);
    Automation::AutomationResult<Automation::MutationResult> result =
        isNew ? runtime->documents().commitNewDocument(context, draft)
              : runtime->documents().commitOpenedDocument(context, draft, path, name, saved,
                                                          sourcePath, version);
    if (isRestore && !path.isEmpty() && !result &&
        result.getError().code == Automation::AutomationErrorCode::OverwriteDenied) {
        // A late claim or file replacement must not prevent recovery of the user's work.
        result = runtime->documents().commitOpenedDocument(context, draft, {}, name, false);
    }
    if (!result) {
        logWorkflowFailure(m_pending.requestId, operationId, result.getError());
        m_error = {tr("Failed to apply project"), result.getError().message};
        return false;
    }

    if (isRestore)
        emit restoreCommitted(m_pending.restore.metadata.backupId);

    return true;
}

bool DocumentWorkflowController::commitAppend(AppendProjectPayload &&payload,
                                              const Automation::CommandContext &context) {
    auto *runtime = automationRuntime();
    auto draft = Automation::documentDraftDto(payload.model);
    for (auto &track : draft.tracks)
        track.colorIndex = 0;
    const auto result = runtime->documents().commitImportedDocument(
        context, draft, payload.importTempo, payload.importTimeSignature);
    if (!result) {
        logWorkflowFailure(m_pending.requestId, Automation::OperationIds::documents::commit_import,
                           result.getError());
        m_error = {tr("Failed to apply project"), result.getError().message};
        return false;
    }
    QList<Track *> importedTracks;
    for (const auto &affected : result.get().affectedObjects) {
        if (affected.kind != Automation::ObjectKind::Track)
            continue;
        for (auto *track : appModel->tracks()) {
            if (track->id() == affected.value) {
                importedTracks.append(track);
                break;
            }
        }
    }
    if (!payload.sourcePath.isEmpty())
        m_lastProjectFolder = QFileInfo(payload.sourcePath).dir().path();
    activateFirstClip(importedTracks);
    return true;
}

void DocumentWorkflowController::activateFirstClip(const QList<Track *> &preferredTracks,
                                                   const Automation::InvocationSource source,
                                                   const QString &clientId,
                                                   const bool clearIfMissing) {
    auto *runtime = automationRuntime();
    if (!runtime || !runtime->windowId())
        return;
    const auto version = runtime->documentVersion();
    const Automation::GuiDocumentCommandContext context{
        .documentId = version.documentId,
        .expectedRevision = version.revision,
        .windowId = *runtime->windowId(),
        .source = source,
        .clientId = clientId,
    };
    const auto &tracks = preferredTracks.isEmpty() ? appModel->tracks() : preferredTracks;
    // Prefer a singing clip so the piano roll opens for the usual case. A
    // document with only audio clips still activates its first clip so the clip
    // editor shows the audio view instead of the empty placeholder.
    const Clip *firstAnyClip = nullptr;
    for (const auto track : tracks) {
        for (const auto clip : track->clips()) {
            if (clip->clipType() != Clip::Singing) {
                if (!firstAnyClip)
                    firstAnyClip = clip;
                continue;
            }
            runtime->facade().setActiveClip(context, Automation::ClipId(clip->id()));
            runtime->facade().showBottomPanelPage(
                {.windowId = *runtime->windowId(), .source = source, .clientId = clientId},
                QStringLiteral("ClipEditor"));
            return;
        }
    }
    if (firstAnyClip) {
        runtime->facade().setActiveClip(context, Automation::ClipId(firstAnyClip->id()));
        runtime->facade().showBottomPanelPage(
            {.windowId = *runtime->windowId(), .source = source, .clientId = clientId},
            QStringLiteral("ClipEditor"));
        return;
    }
    if (clearIfMissing)
        runtime->facade().setActiveClip(context, std::nullopt);
}

QString DocumentWorkflowController::suggestedSavePath() const {
    return DocumentWorkflowPathUtils::suggestedSavePath(projectPath(), m_lastProjectFolder,
                                                        projectName());
}

void DocumentWorkflowController::rejectBusyRequest() {
    if (m_ui)
        m_ui->showDocumentWorkflowBusy();
}
