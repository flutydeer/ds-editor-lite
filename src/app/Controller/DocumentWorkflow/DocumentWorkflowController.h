#ifndef DOCUMENTWORKFLOWCONTROLLER_H
#define DOCUMENTWORKFLOWCONTROLLER_H

#define documentWorkflowController DocumentWorkflowController::instance()

#include "Automation/AutomationTypes.h"
#include "Automation/DocumentAutomationFacade.h"
#include "DocumentWorkflowRevisionGuard.h"
#include "ProjectLoadTypes.h"
#include <lite/Core/Singleton.h>

#include <QObject>
#include <QStringList>

#include <optional>

class IDocumentWorkflowUi;
class IProjectLoadSession;
class ProgressDialog;
class QState;
class QStateMachine;
class Track;

enum class DocumentOperation { New, Open, Import, Save, SaveAs, Restore };
enum class TerminationMode { Exit, Restart };
enum class TerminationSavePolicy { Prompt, RejectUnsaved, Discard };
enum class TerminationRequestResult { Accepted, Busy, UnsavedChanges };

class DocumentWorkflowController final : public QObject {
    Q_OBJECT

private:
    explicit DocumentWorkflowController(QObject *parent = nullptr);
    ~DocumentWorkflowController() override;

public:
    LITE_SINGLETON_DECLARE_INSTANCE(DocumentWorkflowController)
    Q_DISABLE_COPY_MOVE(DocumentWorkflowController)

    void setUi(IDocumentWorkflowUi *ui);
    void initializeNewDocument();
    void handleDocumentCommitted(const Automation::DocumentCommitInfo &info,
                                 bool recentFilesChanged);

    void requestNew();
    void requestOpen(const QString &path);
    void requestImport(const QString &path);
    // Loads a recovery backup into this document. The document takes the given identity instead of
    // the backup file's path and starts off its save point, so the user keeps whatever the backup
    // captured and the next save follows the normal workflow. The reference directory is the folder
    // the backup encoded its audio paths against, which is the original project folder rather than
    // the backup folder.
    void requestRestore(const QString &backupPath, const QString &restorePath,
                        const QString &projectName, const QString &referenceDirectory);
    void requestSave();
    void requestSaveAs();
    TerminationRequestResult
        requestTermination(TerminationMode mode,
                           TerminationSavePolicy savePolicy = TerminationSavePolicy::Prompt);
    void cancelCurrentOperation();
    void setDecisionPending(bool pending);

    // Commits the host exit: arms the process watchdog first, then freezes the
    // document so no queued or later workflow can touch it. Idempotent. The GUI
    // calls it from the direct terminationApproved handler, before the queued
    // close() and before any synchronous log or wait.
    void commitShutdown();
    [[nodiscard]] bool shutdownCommitted() const;

    [[nodiscard]] bool busy() const;
    [[nodiscard]] std::optional<Automation::DocumentSnapshotDto> documentSnapshot() const;
    [[nodiscard]] QString projectPath() const;
    [[nodiscard]] QString projectName() const;

    void setWindowNumber(int number) {
        m_windowNumber = number;
    }
    [[nodiscard]] QString lastProjectFolder() const;
    [[nodiscard]] QStringList recentProjectFiles() const;
    void clearRecentProjectFiles();
    void removeRecentProjectFile(const QString &filePath);

signals:
    void busyChanged(bool busy);
    void documentIdentityChanged();
    // Emitted after a recovery backup was applied to the document. The backup file itself is only
    // released at this point, so a failed restore keeps its recoverable content.
    void restoreCommitted(const QString &backupPath);
    void recentProjectFilesChanged(const QStringList &filePaths);
    void terminationApproved(TerminationMode mode);

    void beginRequested();
    void validationCompleted();
    void saveDecisionCompleted();
    void savePathSelectionCompleted();
    void saveCompleted();
    void operationFailed();
    void sessionStarted();
    void sessionReadyEvent();
    void sessionFailedEvent();
    void sessionCanceledEvent();
    void cancelSessionRequested();
    void commitRevalidationRequired();
    void commitFinished();
    void failureHandled();

private:
    enum class ValidationResult {
        AwaitSaveDecision,
        AwaitSavePath,
        Save,
        StartSession,
        Commit,
        Finish,
        Fail,
    };
    enum class SaveDecisionResult { SaveWithPath, SaveWithoutPath, Discard, Cancel };
    enum class SavePathResult { Selected, Canceled };
    enum class SaveResult { SucceededAndResume, SucceededAndFinish, FailedAndResume, Failed };

    struct PendingRequest {
        quint64 requestId = 0;
        Automation::DocumentVersion generationAnchor;
        DocumentWorkflowRevisionGuard revisionGuard;
        std::optional<DocumentOperation> operation;
        std::optional<TerminationMode> termination;
        QString filePath;
        QString restorePath;
        QString restoreProjectName;
        QString restoreReferenceDirectory;
    };

    void initializeStateMachine();
    void begin(DocumentOperation operation, const QString &filePath = {},
               const QString &restorePath = {}, const QString &restoreProjectName = {},
               const QString &restoreReferenceDirectory = {});
    void validatePendingRequest();
    void askSaveDecision();
    void askSavePath();
    void attemptSave();
    void performSave();
    void createSession();
    void startSession();
    void commitPreparedProject();
    void enterIdle();
    void enterFailed();
    void cleanSession();
    void ensureProgressDialog(const ProjectLoadProgress &progress);
    void closeProgressDialog();
    void handleSessionReady(IProjectLoadSession *session);
    void handleSessionFailed(IProjectLoadSession *session, const ProjectOperationError &error);
    void handleSessionCanceled(IProjectLoadSession *session);
    void prepareNewProject();
    bool commitReplace(ReplaceProjectPayload &&payload,
                       const Automation::CommandContext &context);
    bool commitAppend(AppendProjectPayload &&payload,
                      const Automation::CommandContext &context);
    void activateFirstClip(
        const QList<Track *> &preferredTracks = {},
        Automation::InvocationSource source = Automation::InvocationSource::TrustedGui,
        const QString &clientId = {}, bool clearIfMissing = false);
    QString suggestedSavePath() const;
    void rejectBusyRequest();

    IDocumentWorkflowUi *m_ui = nullptr;
    int m_windowNumber = 0;
    QStateMachine *m_machine = nullptr;
    QState *m_idleState = nullptr;
    QState *m_validatingState = nullptr;
    QState *m_awaitingSaveDecisionState = nullptr;
    QState *m_awaitingSavePathState = nullptr;
    QState *m_savingState = nullptr;
    QState *m_startingSessionState = nullptr;
    QState *m_runningSessionState = nullptr;
    QState *m_committingState = nullptr;
    QState *m_cancelingSessionState = nullptr;
    QState *m_failedState = nullptr;
    IProjectLoadSession *m_session = nullptr;
    ProgressDialog *m_progressDialog = nullptr;
    PendingRequest m_pending;
    PreparedProject m_prepared;
    ProjectOperationError m_error;
    QString m_savePath;
    QString m_lastProjectFolder;
    std::optional<TerminationMode> m_terminationAfterCancellation;
    quint64 m_nextRequestId = 0;
    bool m_busy = false;
    bool m_skipSaveGuard = false;
    bool m_resumeAfterSave = false;
    ValidationResult m_validationResult = ValidationResult::Finish;
    SaveDecisionResult m_saveDecisionResult = SaveDecisionResult::Cancel;
    SavePathResult m_savePathResult = SavePathResult::Canceled;
    SaveResult m_saveResult = SaveResult::Failed;
};

#endif // DOCUMENTWORKFLOWCONTROLLER_H
