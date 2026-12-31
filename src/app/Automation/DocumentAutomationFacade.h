#ifndef DOCUMENTAUTOMATIONFACADE_H
#define DOCUMENTAUTOMATIONFACADE_H

#include "AutomationDispatcher.h"
#include "AutomationTaskManager.h"
#include "CommandCommitter.h"
#include "ProjectAutomationDtos.h"

#include <functional>

class AppModel;

namespace Automation {

    struct DocumentSnapshotDto {
        DocumentVersion document;
        QString path;
        QString projectName;
        DocumentLifecycleState lifecycle = DocumentLifecycleState::Active;
        bool busy = false;
        bool saved = true;
    };

    struct DocumentCommitInfo {
        OperationId operationId;
        DocumentVersion previous;
        DocumentSnapshotDto current;
        QString sourcePath;
        InvocationSource source = InvocationSource::TrustedGui;
        QString clientId;
    };

    struct DocumentRuntimeServices {
        std::function<void(const LoopSettings &)> applyLoopSettings;
        std::function<bool(const QString &, const AppModel *, QByteArray &, QString &)>
            serializeProject;
        std::function<void(const DocumentId &)> beforeReplaceGeneration;
        // Invoked inside the replace transaction, after the previous generation's
        // asynchronous work was discarded and before the new model is installed.
        // Host-side calls only: the session is still in Replacing, so any command
        // routed through the dispatcher would be rejected as document-busy.
        std::function<void()> resetDocumentScopedState;
        // The active document is available for synchronous queries by commit observers.
        std::function<void(const DocumentCommitInfo &)> afterCommit;
        std::function<bool(const QString &)> pathOwnedByAnotherDocument;
    };

    class DocumentAutomationFacade final {
    public:
        DocumentAutomationFacade(AutomationDispatcher &dispatcher, CommandCommitter &committer,
                                 AutomationTaskManager &tasks,
                                 DocumentRuntimeServices services = {});

        AutomationResult<DocumentSnapshotDto> getDocument(const DocumentId &documentId);

        [[nodiscard]] const QString &committingPath() const {
            return m_committingPath;
        }
        static DocumentDraftDto newDocumentDraft(bool defaultTemplate);
        AutomationResult<MutationResult> commitNewDocument(const CommandContext &context,
                                                           const DocumentDraftDto &document);
        AutomationResult<MutationResult>
            commitOpenedDocument(const CommandContext &context, const DocumentDraftDto &document,
                                 const QString &path, const QString &projectName,
                                 bool savedBaseline, const QString &sourcePath = {},
                                 std::optional<FileSystem::FileVersion> sourceVersion = {});
        AutomationResult<MutationResult> commitImportedDocument(const CommandContext &context,
                                                                const DocumentDraftDto &document,
                                                                bool importTempo,
                                                                bool importTimeSignature);
        // Ordinary saves compare against the document's last read or write. An explicit
        // overwrite decision is valid only for the version that prompted it.
        AutomationResult<MutationResult>
            saveDocument(const CommandContext &context, const QString &path,
                         bool allowOverwrite = true,
                         std::optional<FileSystem::FileVersion> confirmedVersion = {},
                         const QString &basePath = {});
        AutomationResult<MutationResult>
            saveDocumentAs(const CommandContext &context, const QString &path,
                           bool allowOverwrite = true,
                           std::optional<FileSystem::FileVersion> confirmedVersion = {});

    private:
        AutomationResult<MutationResult>
            replaceDocument(const OperationId &operationId, const CommandContext &context,
                            const DocumentDraftDto &document, const QString &path,
                            const QString &projectName, bool savedBaseline,
                            const QString &sourcePath,
                            std::optional<FileSystem::FileVersion> sourceVersion = {});
        AutomationResult<MutationResult>
            saveDocumentWithOperation(const OperationId &operationId, const CommandContext &context,
                                      const QString &path, bool allowOverwrite,
                                      std::optional<FileSystem::FileVersion> confirmedVersion,
                                      const QString &basePath = {});
        void notifyCommitted(const OperationId &operationId, const CommandContext &context,
                             const MutationResult &result, const DocumentSession &session,
                             const QString &sourcePath) const;

        AutomationDispatcher &m_dispatcher;
        CommandCommitter &m_committer;
        AutomationTaskManager &m_tasks;
        DocumentRuntimeServices m_services;
        QString m_committingPath;
    };

} // namespace Automation

#endif // DOCUMENTAUTOMATIONFACADE_H
