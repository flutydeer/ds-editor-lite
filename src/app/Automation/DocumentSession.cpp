#include "DocumentSession.h"

namespace Automation {

    DocumentSession::DocumentSession(AppModel *model, HistoryManager *historyManager)
        : m_model(model), m_historyManager(historyManager), m_documentId(DocumentId::create()) {
    }

    DocumentVersion DocumentSession::version() const {
        return {m_documentId, m_revision};
    }

    const DocumentId &DocumentSession::documentId() const {
        return m_documentId;
    }

    Revision DocumentSession::revision() const {
        return m_revision;
    }

    AppModel *DocumentSession::model() const {
        return m_model;
    }

    HistoryManager *DocumentSession::history() const {
        return m_historyManager;
    }

    const QString &DocumentSession::path() const {
        return m_path;
    }

    const FileSystem::FileVersion &DocumentSession::fileVersion() const {
        return m_fileVersion;
    }

    const QString &DocumentSession::projectName() const {
        return m_projectName;
    }

    DocumentLifecycleState DocumentSession::lifecycleState() const {
        return m_lifecycleState;
    }

    bool DocumentSession::isBusy() const {
        return m_busy || modelInUse();
    }

    bool DocumentSession::modelInUse() const {
        return !m_modelUsers.isEmpty();
    }

    AutomationError DocumentSession::busyError() const {
        auto error = AutomationError::documentBusy(m_documentId);
        if (m_lifecycleState == DocumentLifecycleState::Closing)
            error.reason = QStringLiteral("closing");
        else if (m_lifecycleState == DocumentLifecycleState::Replacing)
            error.reason = QStringLiteral("replacing");
        else if (m_modelUsers.contains(DocumentModelUse::Dialog))
            error.reason = QStringLiteral("dialog");
        else if (m_modelUsers.contains(DocumentModelUse::AudioExport))
            error.reason = QStringLiteral("audio_export");
        return error;
    }

    void DocumentSession::setPathAndProjectName(QString path, QString projectName,
                                                FileSystem::FileVersion fileVersion) {
        m_path = std::move(path);
        m_projectName = std::move(projectName);
        m_fileVersion = std::move(fileVersion);
    }

    void DocumentSession::setLifecycleState(const DocumentLifecycleState state) {
        // A committed closing is final. An operation that was already running may
        // still try to leave Closing (Replacing -> Active), and that would reopen a
        // document the host has already frozen.
        if (m_closingCommitted && state != DocumentLifecycleState::Closing)
            return;
        m_lifecycleState = state;
    }

    void DocumentSession::setBusy(const bool busy) {
        m_busy = busy;
        scheduleIdleResults();
    }

    void DocumentSession::setModelUseDepth(const DocumentModelUse reason, const qsizetype depth) {
        if (depth > 0)
            m_modelUsers.insert(reason, depth);
        else
            m_modelUsers.remove(reason);
        scheduleIdleResults();
    }

    void DocumentSession::whenIdle(const DocumentId &documentId, QObject *receiver,
                                   std::function<void()> apply) {
        if (m_closingCommitted || m_documentId != documentId || !receiver)
            return;
        if (!isBusy() && m_pendingResults.isEmpty()) {
            apply();
            return;
        }
        m_pendingResults.append({receiver, std::move(apply)});
        scheduleIdleResults();
    }

    void DocumentSession::scheduleIdleResults() {
        if (isBusy() || m_drainScheduled || m_pendingResults.isEmpty())
            return;
        // Let the releasing workflow, modal scope or exporter finish its own cleanup first.
        m_drainScheduled = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                const QPointer<DocumentSession> guard(this);
                while (guard && !isBusy() && !m_pendingResults.isEmpty()) {
                    auto result = m_pendingResults.takeFirst();
                    if (result.receiver)
                        result.apply();
                }
                if (guard)
                    m_drainScheduled = false;
            },
            Qt::QueuedConnection);
    }

    void DocumentSession::commitClosing() {
        m_closingCommitted = true;
        m_pendingResults.clear();
        m_lifecycleState = DocumentLifecycleState::Closing;
    }

    DocumentVersion DocumentSession::replaceGeneration(QString path, QString projectName,
                                                       FileSystem::FileVersion fileVersion) {
        m_pendingResults.clear();
        m_documentId = DocumentId::create();
        m_revision = 0;
        m_changes = {};
        setPathAndProjectName(std::move(path), std::move(projectName), std::move(fileVersion));
        if (!m_closingCommitted)
            m_lifecycleState = DocumentLifecycleState::Active;
        // 工作流 busy 由外层操作持有，文档换代时必须保留。
        m_idempotencyStore.clear();
        return version();
    }

    DocumentVersion DocumentSession::advanceRevision(const RevisionScope &written) {
        m_changes.record(++m_revision, written);
        return version();
    }

    std::optional<AutomationError>
        DocumentSession::revisionConflict(const Revision base,
                                          const RevisionScope &dependencies) const {
        return m_changes.conflict(version(), base, dependencies);
    }

    IdempotencyStore &DocumentSession::idempotencyStore() {
        return m_idempotencyStore;
    }

    const IdempotencyStore &DocumentSession::idempotencyStore() const {
        return m_idempotencyStore;
    }

} // namespace Automation
