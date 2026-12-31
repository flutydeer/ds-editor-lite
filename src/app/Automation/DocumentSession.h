#ifndef DOCUMENTSESSION_H
#define DOCUMENTSESSION_H

#include "AutomationTypes.h"
#include "IdempotencyStore.h"
#include "DocumentChanges.h"
#include <lite/Support/FileTarget.h>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <functional>

class AppModel;
class HistoryManager;

namespace Automation {

    enum class DocumentLifecycleState {
        Active,
        Replacing,
        Closing,
    };

    enum class DocumentModelUse { Dialog, AudioExport };

    class DocumentSession final : public QObject {
    public:
        DocumentSession(AppModel *model, HistoryManager *historyManager);

        [[nodiscard]] DocumentVersion version() const;
        [[nodiscard]] const DocumentId &documentId() const;
        [[nodiscard]] Revision revision() const;
        [[nodiscard]] AppModel *model() const;
        [[nodiscard]] HistoryManager *history() const;
        [[nodiscard]] const QString &path() const;
        [[nodiscard]] const FileSystem::FileVersion &fileVersion() const;
        [[nodiscard]] const QString &projectName() const;
        [[nodiscard]] DocumentLifecycleState lifecycleState() const;
        [[nodiscard]] bool isBusy() const;
        [[nodiscard]] bool modelInUse() const;

        void setPathAndProjectName(QString path, QString projectName,
                                   FileSystem::FileVersion fileVersion = {});
        void setLifecycleState(DocumentLifecycleState state);
        void setBusy(bool busy);
        void setModelUseDepth(DocumentModelUse reason, qsizetype depth);
        void whenIdle(const DocumentId &documentId, QObject *receiver, std::function<void()> apply);

        // Commits the document to Closing. Irreversible: later lifecycle updates from
        // an operation that was already in flight are ignored, so a replacement race
        // cannot reopen a document that is on its way out.
        void commitClosing();

        DocumentVersion replaceGeneration(QString path, QString projectName,
                                          FileSystem::FileVersion fileVersion = {});
        DocumentVersion advanceRevision(const RevisionScope &written = {});
        [[nodiscard]] std::optional<AutomationError>
            revisionConflict(Revision base, const RevisionScope &dependencies) const;
        [[nodiscard]] AutomationError busyError() const;

        IdempotencyStore &idempotencyStore();
        const IdempotencyStore &idempotencyStore() const;

    private:
        struct PendingResult {
            QPointer<QObject> receiver;
            std::function<void()> apply;
        };

        void scheduleIdleResults();

        AppModel *m_model;
        HistoryManager *m_historyManager;
        DocumentId m_documentId;
        Revision m_revision = 0;
        DocumentChanges m_changes;
        QString m_path;
        FileSystem::FileVersion m_fileVersion;
        QString m_projectName;
        DocumentLifecycleState m_lifecycleState = DocumentLifecycleState::Active;
        bool m_busy = false;
        QHash<DocumentModelUse, qsizetype> m_modelUsers;
        QList<PendingResult> m_pendingResults;
        bool m_drainScheduled = false;
        bool m_closingCommitted = false;
        IdempotencyStore m_idempotencyStore;
    };

} // namespace Automation

#endif // DOCUMENTSESSION_H
