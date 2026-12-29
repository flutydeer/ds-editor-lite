#include "DocumentWindowManager.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/Public/PublicAutomationHostAdapter.h"
#include "Bootstrap/Restarter.h"
#include "Bootstrap/WindowPlacement.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowPathUtils.h"
#include "MainWindow.h"
#include "DetachedPanelWindow.h"
#include "Modules/AutoRecover/AutoRecoverScanTask.h"
#include "Modules/AutoRecover/AutoRecoverScheduler.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Recovery/DocumentRecoveryDialog.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppOptions/Options/DeveloperOption.h"
#include "Controller/PlaybackController.h"
#include <lite/History/HistoryManager.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/Tasking/Task.h>
#include <lite/GUI/Utils/WindowDialogs.h>

#include <QGuiApplication>
#include <QEvent>
#include <QFileInfo>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QWindow>
#include <QSet>

#include <algorithm>

namespace {
    DocumentWindowManager *manager = nullptr;

    void discardAutoRecover(const DocumentWindowManager::Document &document) {
        if (auto *scheduler = document.context->autoRecover())
            scheduler->discardBackup();
    }
}

DocumentWindowManager::Document::~Document() {
    const SingletonRegistry::Scope scope(context->services());
    placement.reset();
    window.reset();
}

DocumentWindowManager::DocumentWindowManager(AppContext &process, LastWindowBehavior behavior)
    : m_process(process),
      m_lastWindowBehavior(process.hasGui() ? behavior : LastWindowBehavior::Quit) {
    Q_ASSERT(!manager);
    manager = this;
    if (keepsRunningWithoutWindows()) {
        const SingletonRegistry::Scope scope(m_process.services());
        m_applicationMenu = std::make_unique<MainMenuView>(nullptr, nullptr);
        m_applicationMenu->setParent(this);
    }
    if (process.hasGui())
        qApp->installEventFilter(this);
}

DocumentWindowManager::~DocumentWindowManager() {
    if (m_process.hasGui())
        qApp->removeEventFilter(this);
    m_documents.clear();
    manager = nullptr;
}

DocumentWindowManager *DocumentWindowManager::instance() {
    return manager;
}

void DocumentWindowManager::configureAutomation(
    Automation::PublicAutomationHostServices &services) {
    using namespace Automation;
    const auto status = [this](bool windows) {
        QJsonArray result;
        for (const auto &entry : m_documents) {
            if (entry->closing || (windows && !entry->window))
                continue;
            auto &runtime = *entry->context->m_coreRuntime;
            const auto version = runtime.documentVersion();
            QJsonObject item{
                {QStringLiteral("document_id"), version.documentId.toString()}
            };
            if (entry->window)
                item.insert(QStringLiteral("active"), entry.get() == m_active);
            if (windows)
                item.insert(QStringLiteral("window_id"), runtime.windowId()->toString());
            else
                item.insert(QStringLiteral("revision"), static_cast<qint64>(version.revision));
            result.append(item);
        }
        return result;
    };
    services.documentStatus = [status] { return status(false); };
    services.windowStatus = [status] { return status(true); };
    services.findDocument = [this](const DocumentId &id) {
        auto *entry = find(id);
        return entry ? entry->context->m_coreRuntime.get() : nullptr;
    };
    services.findOpenPath = [this](const QString &path) {
        auto *entry = findPath(path);
        return entry ? entry->context->m_coreRuntime.get() : nullptr;
    };
    services.activateWindow = [this](CoreRuntime &runtime) {
        if (auto *entry = find(runtime.documentVersion().documentId))
            activate(*entry);
    };
    services.pendingOpen = [this](CoreRuntime &runtime, const QString &path) {
        auto *entry = find(runtime.documentVersion().documentId);
        return entry && DocumentWorkflowPathUtils::projectPathsEqual(
                            entry->openingPath,
                            DocumentWorkflowPathUtils::normalizedProjectPath(path))
                   ? entry->openingTask
                   : TaskId{};
    };
    services.trackOpen = [this](CoreRuntime &runtime, const QString &path, const TaskId &task) {
        auto *entry = find(runtime.documentVersion().documentId);
        if (!entry)
            return;
        entry->openingPath = DocumentWorkflowPathUtils::normalizedProjectPath(path);
        entry->openingTask = task;
        runtime.automationTasks().addTerminalCallback(task, [owner = QPointer(this),
                                                             context = entry->context,
                                                             task](const AutomationTaskSnapshot &) {
            auto *entry = owner ? owner->find(context) : nullptr;
            if (entry && entry->openingTask == task) {
                entry->openingTask = {};
                entry->openingPath.clear();
            }
        });
    };
    services.bindDocument = [this](CoreRuntime &runtime) {
        auto *entry = find(runtime.documentVersion().documentId);
        return createPublicAutomationHostServices(runtime, entry->context->m_appModel,
                                                  m_process.m_synthrtEngine);
    };
    services.createDocument = [this] {
        return m_terminating ? nullptr : createDocument().context->m_coreRuntime.get();
    };
    services.discardCreatedDocument = [this](CoreRuntime &runtime) {
        if (auto *entry = find(runtime.documentVersion().documentId))
            retire(*entry);
    };
    services.closeDocument = [this](CoreRuntime &runtime,
                                    bool discard) -> AutomationResult<DocumentVersion> {
        auto *entry = find(runtime.documentVersion().documentId);
        if (!entry || !close(*entry, discard ? TerminationSavePolicy::Discard
                                             : TerminationSavePolicy::RejectUnsaved))
            return AutomationError::documentBusy(runtime.documentVersion().documentId);
        return entry->closing ? DocumentVersion{} : runtime.documentVersion();
    };
}

DocumentWindowManager::Document &DocumentWindowManager::createDocument() {
    m_windowless = false;
    auto entry = std::make_unique<Document>();
    // The first document uses the runtime that also hosts the process services.
    if (m_nextWindowNumber != 1)
        entry->ownedContext = std::make_unique<AppContext>(m_process);
    entry->context = entry->ownedContext ? entry->ownedContext.get() : &m_process;
    const SingletonRegistry::Scope scope(entry->context->services());
    const auto number = m_nextWindowNumber++;
    auto &document = *entry;
    if (!m_process.hasGui()) {
        if (entry->ownedContext)
            entry->context->initializeDefaultDocument();
        m_documents.push_back(std::move(entry));
        return document;
    }
    documentWorkflowController->setWindowNumber(number);
    entry->window = std::make_unique<MainWindow>();
    entry->placement = std::make_unique<WindowPlacement>(*entry->window);
    entry->placement->restoreOrPlace(appOptions->window()->mainWindowGeometry());
    m_documents.push_back(std::move(entry));
    if (!m_active)
        m_active = &document;
    connect(documentWorkflowController, &DocumentWorkflowController::busyChanged,
            document.window.get(), [&document](bool busy) {
                if (!busy && document.openingTask.isNull())
                    document.openingPath.clear();
            });
    // The recovery offer waits for the startup load: a document that is still busy keeps the scan
    // from starting, and the transition to idle retries it.
    connect(documentWorkflowController, &DocumentWorkflowController::busyChanged, this,
            [this](const bool busy) {
                if (!busy)
                    tryOfferRecovery();
            });
    // The backup is only released once the recovered content actually reached the document. The
    // restored document is dirty from the start and never returns to its save point, so the
    // fingerprint of the file it is now based on has to be recorded here.
    connect(documentWorkflowController, &DocumentWorkflowController::restoreCommitted, this,
            [this, &document](const QString &backupPath) {
                AutoRecover::removeBackup(QFileInfo(backupPath).completeBaseName());
                if (auto *scheduler = document.context->autoRecover())
                    scheduler->captureBaseline();
                Toast::show(tr("Restored from automatic backup"));
            });
    activate(document);
    return document;
}

DocumentWindowManager::Document *
    DocumentWindowManager::find(const Automation::DocumentId &id) const {
    for (const auto &entry : m_documents)
        if (!entry->closing && entry->context->m_coreRuntime->documentVersion().documentId == id)
            return entry.get();
    return nullptr;
}

DocumentWindowManager::Document *DocumentWindowManager::find(const AppContext *context) const {
    for (const auto &entry : m_documents)
        if (!entry->closing && entry->context == context)
            return entry.get();
    return nullptr;
}

DocumentWindowManager::Document *DocumentWindowManager::findPath(const QString &path) const {
    using namespace DocumentWorkflowPathUtils;
    if (path.isEmpty())
        return nullptr;
    const auto normalized = normalizedProjectPath(path);
    for (const auto &entry : m_documents) {
        if (entry->closing)
            continue;
        const auto &saved = entry->context->m_coreRuntime->documentPath();
        if ((!saved.isEmpty() && projectPathsEqual(normalized, normalizedProjectPath(saved))) ||
            projectPathsEqual(normalized, entry->openingPath))
            return entry.get();
    }
    return nullptr;
}

DocumentWindowManager::Document *DocumentWindowManager::active() const {
    return m_active;
}

void DocumentWindowManager::activateApplication() {
    if (m_terminating)
        return;
    if (m_active) {
        activate(*m_active);
    } else if (m_windowless && !QGuiApplication::modalWindow() &&
               !WindowDialogs::DialogExecution::activeFor(m_process.services())) {
        createDocument();
    }
}

void DocumentWindowManager::activate(Document &document) const {
    auto *window = document.window.get();
    if (!window)
        return;
    if (window->windowStates().testFlag(Qt::WindowMinimized))
        window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
    auto *dialog = WindowDialogs::blockingWindow(*window);
    if (dialog) {
        dialog->raise();
        dialog->requestActivate();
        return;
    }
    window->setVisible(true);
    window->raise();
    window->requestActivate();
}

bool DocumentWindowManager::eventFilter(QObject *watched, QEvent *event) {
    if (watched == qApp && event->type() == QEvent::Quit && keepsRunningWithoutWindows()) {
        // Cocoa sends Quit for process termination, including the Dock's Quit command.
        event->setAccepted(terminate(TerminationMode::Exit, TerminationSavePolicy::Prompt) ==
                           TerminationRequestResult::Accepted);
        return true;
    }
    if (!m_terminating && event->type() == QEvent::WindowActivate) {
        for (const auto &entry : m_documents) {
            if (!entry->closing && (watched == entry->window.get() ||
                                    watched == entry->window->detachedPanelWindow())) {
                m_active = entry.get();
                break;
            }
        }
    }
    return false;
}

void DocumentWindowManager::open(const QStringList &paths, Document *firstTarget) {
    if (m_terminating)
        return;
    for (const auto &path : paths) {
        if (path.isEmpty())
            continue;
        if (auto *existing = findPath(path)) {
            activate(*existing);
            continue;
        }
        auto &document = firstTarget ? *firstTarget : createDocument();
        firstTarget = nullptr;
        const SingletonRegistry::Scope scope(document.context->services());
        if (documentWorkflowController->busy())
            continue;
        document.openingPath = DocumentWorkflowPathUtils::normalizedProjectPath(path);
        documentWorkflowController->requestOpen(document.openingPath);
    }
}

void DocumentWindowManager::offerRecoveredDocuments() {
    if (m_terminating || m_recoveryOffer != RecoveryOffer::Idle ||
        !m_process.m_appOptions->general()->autoRecoveryEnabled)
        return;
    m_recoveryOffer = RecoveryOffer::WaitingForDocuments;
    tryOfferRecovery();
}

void DocumentWindowManager::tryOfferRecovery() {
    if (m_recoveryOffer != RecoveryOffer::WaitingForDocuments || m_terminating)
        return;
    // Waiting for every document to finish loading keeps the dialog from covering the project the
    // user asked to open on the command line.
    for (const auto &entry : m_documents) {
        if (entry->closing)
            continue;
        const auto &runtime = *entry->context->m_coreRuntime;
        if (runtime.documentBusy(runtime.documentVersion().documentId))
            return;
    }
    m_recoveryOffer = RecoveryOffer::Scanning;

    QSet<QString> openPaths;
    for (const auto &entry : m_documents) {
        if (entry->closing)
            continue;
        const auto &path = entry->context->m_coreRuntime->documentPath();
        if (!path.isEmpty())
            openPaths.insert(DocumentWorkflowPathUtils::normalizedProjectPath(path));
    }

    const auto retentionDays =
        m_process.m_appOptions->developer()->autoRecoveryRetentionDays;
    auto *task = new AutoRecoverScanTask(openPaths, retentionDays);
    connect(task, &Task::finished, this, [this, task] { onRecoveryScanFinished(task); });
    connect(task, &Task::finished, QCoreApplication::instance(), [task] {
        taskManager->removeTask(task);
        task->deleteLater();
    });
    taskManager->addTask(task);
    taskManager->startTask(task);
}

void DocumentWindowManager::onRecoveryScanFinished(AutoRecoverScanTask *task) {
    if (m_terminating || m_recoveryOffer != RecoveryOffer::Scanning)
        return;
    m_recoveryOffer = RecoveryOffer::Finished;
    const auto report = task->takeReport();
    if (m_process.m_appOptions->general()->autoRecoveryEnabled && !report.candidates.isEmpty())
        presentRecovery(report.candidates);
}

void DocumentWindowManager::presentRecovery(
    const QList<AutoRecover::RecoveryCandidate> &candidates) {
    if (!m_active || !m_active->window)
        return;
    const SingletonRegistry::Scope scope(m_active->context->services());
    auto *dialog = new DocumentRecoveryDialog(candidates, m_active->window.get());
    m_recoveryDialog = dialog;
    connect(dialog, &QuickFormDialog::finished, dialog, &QObject::deleteLater);
    connect(dialog, &QuickFormDialog::accepted, this, [this, dialog] {
        if (dialog->deleteRequested()) {
            QStringList failures;
            for (const auto &candidate : dialog->candidates()) {
                const auto &id = candidate.metadata.backupId;
                if (const auto failed = AutoRecover::removeBackup(id); !failed.isEmpty())
                    failures.append(failed);
            }
            if (!failures.isEmpty())
                MessageDialog::showNotice(tr("Document Recovery"), tr("Could not delete backups"),
                                          failures.join(u'\n'), tr("Close"), dialog->transientParent());
            return;
        }
        restoreDocuments(dialog->selectedCandidates());
    });
    dialog->show();
}

QStringList DocumentWindowManager::clearRecoveryBackups(const QSet<QString> &confirmedIds) {
    if (auto *windows = instance()) {
        windows->m_recoveryOffer = RecoveryOffer::Finished;
        if (windows->m_recoveryDialog)
            windows->m_recoveryDialog->close();
        for (const auto &entry : windows->m_documents) {
            if (auto *scheduler = entry->context->autoRecover())
                scheduler->stopTrackingBackup();
        }
    }
    return AutoRecover::removeBackups(confirmedIds);
}

bool DocumentWindowManager::documentClosing(const AppContext *context) const {
    for (const auto &entry : m_documents) {
        if (entry->context == context)
            return entry->closing;
    }
    return false;
}

void DocumentWindowManager::restoreDocuments(
    const QList<AutoRecover::RecoveryCandidate> &candidates) {
    if (candidates.isEmpty() || m_terminating)
        return;

    // A single backup replaces the pristine startup document instead of opening next to it.
    Document *reuse = nullptr;
    if (candidates.size() == 1 && m_active != nullptr && m_active->window != nullptr) {
        const auto &history = *m_active->context->m_historyManager;
        if (m_active->context->m_coreRuntime->documentPath().isEmpty() && history.isOnSavePoint() &&
            !history.canUndo())
            reuse = m_active;
    }

    for (const auto &candidate : candidates) {
        auto &document = reuse != nullptr ? *reuse : createDocument();
        reuse = nullptr;
        const SingletonRegistry::Scope scope(document.context->services());
        // The scan approved this path before the dialog opened. Ask again: the file may have been
        // rewritten in the meantime, and attaching to it would let a save overwrite those changes.
        const auto restorePath = AutoRecover::restorablePath(candidate);
        if (!restorePath.isEmpty()) {
            document.openingPath = DocumentWorkflowPathUtils::normalizedProjectPath(restorePath);
        }
        // The backup encoded audio paths relative to the original project folder, not to the
        // backup folder the loader saw.
        const auto &metadata = candidate.metadata;
        const auto referenceDirectory =
            QFileInfo(metadata.originalPath.isEmpty() ? restorePath : metadata.originalPath)
                .absolutePath();
        documentWorkflowController->requestRestore(AutoRecover::contentPath(metadata.backupId),
                                                   restorePath, metadata.projectName,
                                                   referenceDirectory);
    }
}

bool DocumentWindowManager::isLastProject(const Document &document) const {
    return std::none_of(m_documents.begin(), m_documents.end(), [&document](const auto &entry) {
        return entry.get() != &document && !entry->closing;
    });
}

bool DocumentWindowManager::confirmClose(Document &document, TerminationSavePolicy policy,
                                         const QString &progress) {
    const SingletonRegistry::Scope scope(document.context->services());
    auto &runtime = *document.context->m_coreRuntime;
    auto version = runtime.documentVersion();
    if (document.closing || runtime.documentBusy(version.documentId))
        return false;
    if (document.context->m_historyManager->isOnSavePoint() ||
        policy == TerminationSavePolicy::Discard) {
        // Discarding is the user's final answer about this document, so its recovery backup goes
        // away with it.
        if (!document.context->m_historyManager->isOnSavePoint())
            discardAutoRecover(document);
        return true;
    }
    if (policy == TerminationSavePolicy::RejectUnsaved || !document.window)
        return false;
    auto *workflow = documentWorkflowController;
    workflow->setDecisionPending(true);
    const auto release = qScopeGuard([workflow] { workflow->setDecisionPending(false); });
    switch (document.window->askCloseDecision(progress, m_terminating)) {
        case SaveDecision::Cancel:
            return false;
        case SaveDecision::Discard:
            if (runtime.documentVersion() != version)
                return false;
            discardAutoRecover(document);
            return true;
        case SaveDecision::Save:
            break;
    }
    QString path = runtime.documentPath();
    if (path.isEmpty())
        path = document.window->chooseDocumentSavePath(DocumentWorkflowPathUtils::suggestedSavePath(
            {}, documentWorkflowController->lastProjectFolder(),
            documentWorkflowController->projectName()));
    if (path.isEmpty())
        return false;
    const auto result = runtime.documents().saveDocument(
        {.expected = version, .source = Automation::InvocationSource::TrustedGui}, path);
    if (!result)
        document.window->showDocumentWorkflowError(
            {tr("Failed to save project"), result.getError().message});
    return bool(result);
}

void DocumentWindowManager::retire(Document &document) {
    const SingletonRegistry::Scope scope(document.context->services());
    document.closing = true;
    if (m_active == &document)
        m_active = nullptr;
    if (document.window) {
        document.window->dockPanel();
        document.window->hide();
    }
    document.context->initializeDefaultDocument();
    QTimer::singleShot(0, this, [this, entry = &document] { releaseRetired(entry); });
    m_windowless = keepsRunningWithoutWindows() && !m_terminating && isLastProject(document);
}

void DocumentWindowManager::releaseRetired(Document *document) {
    if (document->context->hasPendingTasks() ||
        document->context->m_coreRuntime->audioExports().hasActiveJobs()) {
        QTimer::singleShot(50, this, [this, document] { releaseRetired(document); });
        return;
    }
    m_documents.remove_if([document](const auto &entry) { return entry.get() == document; });
    if (m_terminating && m_documents.empty())
        QCoreApplication::exit(0);
}

bool DocumentWindowManager::close(Document &document, TerminationSavePolicy policy,
                                  CloseTarget target) {
    if (m_terminating || document.closing)
        return false;
    const bool quitOnClose = target == CloseTarget::MainWindow && !keepsRunningWithoutWindows();
    if (quitOnClose && isLastProject(document))
        return terminate(TerminationMode::Exit, policy) == TerminationRequestResult::Accepted;
    if (!confirmClose(document, policy))
        return false;
    const SingletonRegistry::Scope scope(document.context->services());
    if (!isLastProject(document)) {
        retire(document);
    } else if (quitOnClose) {
        // The other windows closed during the prompt, which already approved this last project.
        return terminate(TerminationMode::Exit, TerminationSavePolicy::Discard) ==
               TerminationRequestResult::Accepted;
    } else if (target == CloseTarget::MainWindow) {
        saveWindowGeometry(document.placement->saveGeometry(), document.window->detachedGeometry());
        retire(document);
    } else if (document.window) {
        document.window->dockPanel();
        documentWorkflowController->initializeNewDocument();
    } else {
        return document.context->initializeDefaultDocument();
    }
    return true;
}

TerminationRequestResult DocumentWindowManager::terminate(TerminationMode mode,
                                                          TerminationSavePolicy policy) {
    if (m_terminating ||
        (m_process.hasGui() && WindowDialogs::DialogExecution::activeFor(m_process.services())))
        return TerminationRequestResult::Busy;
    QList<Document *> remaining;
    int dirty = 0;
    for (const auto &entry : m_documents) {
        if (entry->closing)
            continue;
        auto &runtime = *entry->context->m_coreRuntime;
        if (runtime.documentBusy(runtime.documentVersion().documentId))
            return TerminationRequestResult::Busy;
        if (!entry->context->m_historyManager->isOnSavePoint())
            ++dirty;
        remaining.append(entry.get());
    }
    if (dirty && policy != TerminationSavePolicy::Discard &&
        (policy == TerminationSavePolicy::RejectUnsaved || !m_process.hasGui()))
        return TerminationRequestResult::UnsavedChanges;
    if (remaining.isEmpty() || !m_process.hasGui()) {
        m_terminating = true;
        m_process.commitShutdown();
        for (auto *entry : remaining) {
            const SingletonRegistry::Scope scope(entry->context->services());
            entry->context->commitShutdown();
            entry->closing = true;
            QTimer::singleShot(0, this, [this, entry] { releaseRetired(entry); });
        }
        taskManager->terminateAllTasks();
        if (mode == TerminationMode::Restart)
            Restarter::requestRestart();
        // Retired windows keep their contexts until outstanding task callbacks have finished.
        if (m_documents.empty())
            QTimer::singleShot(0, this, [] { QCoreApplication::exit(0); });
        return TerminationRequestResult::Accepted;
    }
    m_terminating = true;
    auto *geometrySource = m_active ? m_active : remaining.front();
    QByteArray mainGeometry, detachedGeometry;
    int index = 0;
    for (auto *entry : remaining) {
        QString progress;
        if (!entry->context->m_historyManager->isOnSavePoint())
            progress = QStringLiteral("%1/%2").arg(++index).arg(dirty);
        if (!confirmClose(*entry, policy, progress)) {
            m_terminating = false;
            m_active = entry;
            activate(*entry);
            return TerminationRequestResult::Busy;
        }
        if (entry == geometrySource) {
            mainGeometry = entry->placement->saveGeometry();
            detachedGeometry = entry->window->detachedGeometry();
        }
        if (entry != remaining.back())
            retire(*entry);
    }
    auto *last = remaining.back();
    const SingletonRegistry::Scope scope(last->context->services());
    m_process.commitShutdown();
    last->context->commitShutdown();
    saveWindowGeometry(mainGeometry, detachedGeometry);
    last->window->finishApplicationExit(mode);
    return TerminationRequestResult::Accepted;
}

void DocumentWindowManager::saveWindowGeometry(const QByteArray &main, const QByteArray &detached) {
    auto *options = m_process.m_appOptions;
    options->window()->setMainWindowGeometry(main);
    if (!detached.isEmpty())
        options->window()->setDetachedPanelGeometry(detached);
    options->saveAndNotify(AppOptionsGlobal::Window);
}
