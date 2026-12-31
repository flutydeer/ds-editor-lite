#include "DocumentAutomationFacade.h"
#include "OperationIds.h"

#include "Controller/Actions/AppModel/ImportProjectActions.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowPathUtils.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QFileInfo>
#include <QScopedValueRollback>

#include <memory>

namespace Automation {
    namespace {
        AutomationError missingRuntime(const QString &message) {
            AutomationError error;
            error.code = AutomationErrorCode::HostCapabilityUnavailable;
            error.message = message;
            return error;
        }

        AutomationError occupiedProjectPath() {
            return {.code = AutomationErrorCode::OverwriteDenied,
                    .message = QObject::tr(
                        "Another open project uses this file. Choose a different path."),
                    .fieldPath = QStringLiteral("path")};
        }

        AutomationError changedProjectFile() {
            return {.code = AutomationErrorCode::OverwriteDenied,
                    .message = QObject::tr("The project file has changed on disk."),
                    .fieldPath = QStringLiteral("overwrite_policy")};
        }

        DocumentSnapshotDto documentSnapshot(const DocumentSession &session) {
            const auto *history = session.history();
            return {
                .document = session.version(),
                .path = session.path(),
                .projectName = session.projectName(),
                .lifecycle = session.lifecycleState(),
                .busy = session.isBusy(),
                .saved = !history || history->isOnSavePoint(),
            };
        }
    }

    DocumentAutomationFacade::DocumentAutomationFacade(AutomationDispatcher &dispatcher,
                                                       CommandCommitter &committer,
                                                       AutomationTaskManager &tasks,
                                                       DocumentRuntimeServices services)
        : m_dispatcher(dispatcher), m_committer(committer), m_tasks(tasks),
          m_services(std::move(services)) {
    }

    AutomationResult<DocumentSnapshotDto>
        DocumentAutomationFacade::getDocument(const DocumentId &documentId) {
        return m_dispatcher.dispatchDocumentQuery<DocumentSnapshotDto>(
            OperationIds::documents::get, documentId, [](DocumentSession &session) {
                return AutomationResult<DocumentSnapshotDto>(documentSnapshot(session));
            });
    }

    DocumentDraftDto DocumentAutomationFacade::newDocumentDraft(const bool defaultTemplate) {
        AppModel model;
        if (defaultTemplate)
            model.newProject();
        return documentDraftDto(model.takeProjectData(), {});
    }

    AutomationResult<MutationResult>
        DocumentAutomationFacade::commitNewDocument(const CommandContext &context,
                                                    const DocumentDraftDto &document) {
        return replaceDocument(OperationIds::documents::commit_new, context, document, {}, {}, true,
                               {});
    }

    AutomationResult<MutationResult> DocumentAutomationFacade::commitOpenedDocument(
        const CommandContext &context, const DocumentDraftDto &document, const QString &path,
        const QString &projectName, const bool savedBaseline, const QString &sourcePath,
        std::optional<FileSystem::FileVersion> sourceVersion) {
        return replaceDocument(OperationIds::documents::commit_open, context, document, path,
                               projectName, savedBaseline, sourcePath.isEmpty() ? path : sourcePath,
                               std::move(sourceVersion));
    }

    AutomationResult<MutationResult> DocumentAutomationFacade::replaceDocument(
        const OperationId &operationId, const CommandContext &context,
        const DocumentDraftDto &document, const QString &path, const QString &projectName,
        const bool savedBaseline, const QString &sourcePath,
        std::optional<FileSystem::FileVersion> sourceVersion) {
        return m_dispatcher.dispatchDocumentCommand(
            operationId, context,
            [this, operationId, context, document, path, projectName, savedBaseline, sourcePath,
             sourceVersion = std::move(sourceVersion)](DocumentSession &session,
                                                       const bool validateOnly) {
                // A file read can finish while a dialog or an audio export uses the live model.
                if (session.modelInUse() || !m_committingPath.isEmpty())
                    return AutomationResult<MutationResult>(
                        AutomationError::documentBusy(session.documentId()));
                if (!path.isEmpty() && m_services.pathOwnedByAnotherDocument &&
                    m_services.pathOwnedByAnotherDocument(path))
                    return AutomationResult<MutationResult>(occupiedProjectPath());
                const QScopedValueRollback reservation(m_committingPath, path);
                auto validation = validate(document);
                if (!validation)
                    return AutomationResult<MutationResult>(validation.getError());
                if (validateOnly) {
                    MutationResult preview;
                    preview.previous = session.version();
                    preview.current = {DocumentId(), 0};
                    preview.changed = true;
                    preview.validatedOnly = true;
                    return AutomationResult<MutationResult>(std::move(preview));
                }
                QList<CreatedObjectRef> createdObjects;
                auto prepared = buildProjectModelData(document, &createdObjects);
                auto *model = session.model();
                auto *history = session.history();
                if (!model || !history)
                    return AutomationResult<MutationResult>(
                        missingRuntime(QStringLiteral("Document runtime is unavailable")));

                FileSystem::FileVersion baseline;
                if (!path.isEmpty()) {
                    baseline = sourceVersion ? *sourceVersion : FileSystem::FileVersion::read(path);
                    // Keep the digest of the input bytes. A file swapped during parsing must
                    // never become the baseline of the older model.
                    if (sourceVersion && (!baseline.known() ||
                                          baseline.target != FileSystem::FileTarget::resolve(path)))
                        return AutomationResult<MutationResult>(changedProjectFile());
                }
                MutationResult result;
                result.previous = session.version();
                session.setLifecycleState(DocumentLifecycleState::Replacing);
                if (m_services.beforeReplaceGeneration)
                    m_services.beforeReplaceGeneration(result.previous.documentId);
                // Reset the document-scoped host state before the model swap so that
                // every rebuild below observes the cleared selection and playback state.
                if (m_services.resetDocumentScopedState)
                    m_services.resetDocumentScopedState();
                history->reset(HistoryManager::ResetState::Saved);
                model->replaceProject(std::move(prepared));
                if (m_services.applyLoopSettings)
                    m_services.applyLoopSettings(document.loopSettings);
                history->reset(savedBaseline ? HistoryManager::ResetState::Saved
                                             : HistoryManager::ResetState::Unsaved);
                result.current = session.replaceGeneration(path, projectName, std::move(baseline));
                m_tasks.replaceDocumentGeneration(result.previous.documentId, result.current,
                                                  context.taskId);
                result.changed = true;
                result.createdObjects = std::move(createdObjects);
                result.presentationEffects.append(QStringLiteral("active_document_changed"));
                notifyCommitted(operationId, context, result, session, sourcePath);
                return AutomationResult<MutationResult>(std::move(result));
            });
    }

    AutomationResult<MutationResult> DocumentAutomationFacade::commitImportedDocument(
        const CommandContext &context, const DocumentDraftDto &document, const bool importTempo,
        const bool importTimeSignature) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::documents::commit_import, context,
            [this, document, importTempo, importTimeSignature](DocumentSession &session,
                                                               const bool validateOnly) {
                auto validation = validate(document);
                if (!validation)
                    return AutomationResult<MutationResult>(validation.getError());
                auto *model = session.model();
                if (!model)
                    return AutomationResult<MutationResult>(
                        missingRuntime(QStringLiteral("Document model is unavailable")));
                const bool timelineChanged =
                    (importTempo && model->timeline().tempos() != document.timeline.tempos()) ||
                    (importTimeSignature &&
                     model->timeline().timeSignatures() != document.timeline.timeSignatures());
                const bool changed = timelineChanged || !document.tracks.isEmpty();
                if (validateOnly)
                    return AutomationResult<MutationResult>(m_committer.preview(session, changed));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                QList<CreatedObjectRef> createdObjects;
                auto prepared = buildProjectModelData(document, &createdObjects);
                QList<ObjectRef> affected;
                affected.reserve(static_cast<qsizetype>(prepared.tracks.size()));
                for (const auto &track : prepared.tracks) {
                    if (track)
                        affected.append({ObjectKind::Track, track->id()});
                }
                auto actions = std::make_unique<ImportProjectActions>(
                    std::move(prepared), importTempo, importTimeSignature, model);
                return m_committer.commit(session, std::move(actions), affected,
                                          std::move(createdObjects));
            });
    }

    AutomationResult<MutationResult> DocumentAutomationFacade::saveDocument(
        const CommandContext &context, const QString &path, const bool allowOverwrite,
        std::optional<FileSystem::FileVersion> confirmedVersion, const QString &basePath) {
        return saveDocumentWithOperation(OperationIds::documents::save, context, path,
                                         allowOverwrite, std::move(confirmedVersion), basePath);
    }

    AutomationResult<MutationResult> DocumentAutomationFacade::saveDocumentAs(
        const CommandContext &context, const QString &path, const bool allowOverwrite,
        std::optional<FileSystem::FileVersion> confirmedVersion) {
        return saveDocumentWithOperation(OperationIds::documents::save_as, context, path,
                                         allowOverwrite, std::move(confirmedVersion));
    }

    AutomationResult<MutationResult> DocumentAutomationFacade::saveDocumentWithOperation(
        const OperationId &operationId, const CommandContext &context, const QString &path,
        const bool allowOverwrite, std::optional<FileSystem::FileVersion> confirmedVersion,
        const QString &basePath) {
        RevisionScope dependencies;
        if (!basePath.isEmpty())
            dependencies.append(RevisionField::documentEdits());
        return m_dispatcher.dispatchDocumentCommand(
            operationId, context,
            [this, operationId, context, path, allowOverwrite, basePath,
             confirmedVersion = std::move(confirmedVersion)](DocumentSession &session,
                                                             const bool validateOnly) {
                if (path.trimmed().isEmpty()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("path"), QStringLiteral("Save path is empty")));
                }
                if (!m_services.serializeProject) {
                    return AutomationResult<MutationResult>(
                        missingRuntime(QStringLiteral("Project saving is unavailable")));
                }
                if (!m_committingPath.isEmpty())
                    return AutomationResult<MutationResult>(
                        AutomationError::documentBusy(session.documentId()));
                const auto occupied = [&] {
                    return m_services.pathOwnedByAnotherDocument &&
                           m_services.pathOwnedByAnotherDocument(path);
                };
                if (occupied())
                    return AutomationResult<MutationResult>(occupiedProjectPath());
                const QScopedValueRollback reservation(m_committingPath, path);
                const auto disk = FileSystem::FileVersion::read(path);
                // Save As can change the destination without advancing the revision.
                // documents.get exposes a resolved path that may differ from the GUI path.
                if (!basePath.isEmpty() &&
                    (path != session.path() || basePath != disk.target.resolvedPath)) {
                    auto failure = AutomationError::revisionConflict(
                        session.documentId(), context.expected.revision, session.revision());
                    failure.reason = QStringLiteral("save_path_changed");
                    failure.fieldPath = QStringLiteral("base_path");
                    failure.message = QStringLiteral("The document save path has changed");
                    return AutomationResult<MutationResult>(std::move(failure));
                }
                if (!allowOverwrite && disk.target.exists()) {
                    AutomationError error;
                    error.code = AutomationErrorCode::OverwriteDenied;
                    error.fieldPath = QStringLiteral("overwrite_policy");
                    error.message = QStringLiteral("The destination file already exists");
                    return AutomationResult<MutationResult>(std::move(error));
                }
                if (!disk.known())
                    return AutomationResult<MutationResult>(AutomationError{
                        .code = AutomationErrorCode::IoError,
                        .message =
                            QObject::tr("Could not verify the destination file: %1").arg(path),
                        .fieldPath = QStringLiteral("path")});
                const auto samePath =
                    DocumentWorkflowPathUtils::projectPathsEqual(session.path(), path);
                if ((confirmedVersion && !confirmedVersion->matches(disk)) ||
                    (!confirmedVersion && samePath && !session.fileVersion().matches(disk)))
                    return AutomationResult<MutationResult>(changedProjectFile());
                MutationResult result;
                result.previous = session.version();
                result.current = result.previous;
                result.changed = true;
                result.validatedOnly = validateOnly;
                if (validateOnly)
                    return AutomationResult<MutationResult>(std::move(result));

                QByteArray content;
                QString errorMessage;
                const auto failure = [&] {
                    return AutomationResult<MutationResult>(
                        AutomationError{.code = AutomationErrorCode::IoError,
                                        .message = errorMessage,
                                        .fieldPath = QStringLiteral("path")});
                };
                if (!m_services.serializeProject(path, session.model(), content, errorMessage))
                    return failure();
                if (occupied())
                    return AutomationResult<MutationResult>(occupiedProjectPath());
                const auto publication = FileSystem::publish(path, content, errorMessage, disk);
                if (publication == FileSystem::Publication::Changed)
                    return AutomationResult<MutationResult>(changedProjectFile());
                if (publication != FileSystem::Publication::Saved)
                    return failure();
                session.setPathAndProjectName(path, QFileInfo(path).fileName(),
                                              FileSystem::FileVersion::fromBytes(
                                                  FileSystem::FileTarget::resolve(path), content));
                if (auto *history = session.history())
                    history->setSavePoint();
                notifyCommitted(operationId, context, result, session, path);
                return AutomationResult<MutationResult>(std::move(result));
            },
            dependencies);
    }

    void DocumentAutomationFacade::notifyCommitted(const OperationId &operationId,
                                                   const CommandContext &context,
                                                   const MutationResult &result,
                                                   const DocumentSession &session,
                                                   const QString &sourcePath) const {
        if (m_services.afterCommit) {
            m_services.afterCommit({.operationId = operationId,
                                    .previous = result.previous,
                                    .current = documentSnapshot(session),
                                    .sourcePath = sourcePath,
                                    .source = context.source,
                                    .clientId = context.clientId});
        }
    }

} // namespace Automation
