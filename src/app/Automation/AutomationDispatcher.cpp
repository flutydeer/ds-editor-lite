#include "AutomationDispatcher.h"

#include <QCryptographicHash>

namespace Automation {

    AutomationDispatcher::AutomationDispatcher(IDocumentSessionResolver &documentResolver,
                                               SingleWindowContext &windowContext)
        : m_documentResolver(documentResolver), m_windowContext(windowContext) {
    }

    bool AutomationDispatcher::requiresPublicBusyAdmission(const InvocationSource source) {
        return source == InvocationSource::PublicMcp ||
               source == InvocationSource::PublicJsonRpc;
    }

    std::optional<AutomationError>
        AutomationDispatcher::gestureError(const DocumentSession &session,
                                           const RevisionScope &dependencies) const {
        if (!m_editConflict || !m_editConflict(dependencies))
            return {};
        auto error = session.busyError();
        error.reason = QStringLiteral("edit_gesture");
        return error;
    }

    std::optional<AutomationError>
        AutomationDispatcher::admissionError(const DocumentSession &session,
                                             const CommandContext &context, const CommandMode mode,
                                             const RevisionScope &dependencies) const {
        const bool external = requiresPublicBusyAdmission(context.source);
        const bool continuation = context.source == InvocationSource::PublicTaskContinuation;
        if ((external || continuation) &&
            (mode == CommandMode::Edit || mode == CommandMode::Writeback)) {
            // A task may own the workflow reservation, but not a later GUI gesture.
            if (external && session.isBusy())
                return session.busyError();
            if (auto error = gestureError(session, dependencies))
                return error;
        }
        if (mode == CommandMode::Writeback || mode == CommandMode::Cancellation)
            return {};
        // A task continuation may have read additional inputs at admission.
        // Only a direct public edit can rely on the facade's declared dependencies.
        return session.revisionConflict(context.expected.revision,
                                        external ? dependencies : RevisionScope{});
    }

    AutomationResult<DocumentVersion>
        AutomationDispatcher::validateDocumentCommand(const CommandContext &context) {
        return runSerialized([&]() -> AutomationResult<DocumentVersion> {
            auto validated = resolveDocumentCommand(context);
            if (!validated)
                return validated.getError();
            const auto &session = validated.get().get();
            if (auto error = admissionError(session, context, CommandMode::Edit, {}))
                return *error;
            return session.version();
        });
    }

    AutomationResult<DocumentVersion>
        AutomationDispatcher::admitDocumentTask(CommandContext &context) {
        auto validated = validateDocumentCommand(context);
        if (validated && requiresPublicBusyAdmission(context.source))
            context.source = InvocationSource::PublicTaskContinuation;
        return validated;
    }

    AutomationResult<DocumentVersion>
        AutomationDispatcher::documentTaskCommitVersion(const OperationId &operationId,
                                                        const DocumentVersion admitted,
                                                        const RevisionScope &dependencies) {
        return dispatchDocumentQuery<DocumentVersion>(
            operationId, admitted.documentId,
            [&](DocumentSession &session) -> AutomationResult<DocumentVersion> {
                if (auto error = gestureError(session, dependencies))
                    return *error;
                if (auto error = session.revisionConflict(admitted.revision, dependencies))
                    return *error;
                return session.version();
            });
    }

    AutomationResult<MutationResult> AutomationDispatcher::dispatchDocumentCommand(
        const OperationId &operationId, const CommandContext &context,
        const DocumentCommandHandler &handler, const RevisionScope &dependencies) {
        return dispatchDocumentCommandResult<MutationResult>(operationId, context, handler,
                                                             dependencies);
    }

    AutomationResult<MutationResult> AutomationDispatcher::dispatchDocumentControlCommand(
        const OperationId &operationId, const CommandContext &context,
        const DocumentCommandHandler &handler) {
        return dispatchDocumentCommandResultImpl<MutationResult>(operationId, context, nullptr,
                                                                 CommandMode::Control, handler);
    }

    AutomationResult<MutationResult>
        AutomationDispatcher::dispatchDocumentCommandWithoutRevisionCheck(
            const OperationId &operationId, const CommandContext &context,
            const DocumentCommandHandler &handler) {
        return dispatchDocumentCommandResultWithoutRevisionCheck<MutationResult>(operationId,
                                                                                 context, handler);
    }

    AutomationResult<std::reference_wrapper<DocumentSession>>
        AutomationDispatcher::resolveDocumentCommand(const CommandContext &context) {
        auto resolved = m_documentResolver.resolveDocument(context.expected.documentId);
        if (!resolved)
            return resolved.getError();
        auto &session = resolved.get().get();
        if (session.lifecycleState() != DocumentLifecycleState::Active)
            return session.busyError();
        return std::ref(session);
    }

    AutomationResult<MutationResult> AutomationDispatcher::dispatchIdempotentDocumentCommand(
        const OperationId &operationId, const CommandContext &context,
        const QByteArray &requestFingerprint, const DocumentCommandHandler &handler,
        const RevisionScope &dependencies) {
        return dispatchIdempotentDocumentCommandResult<MutationResult>(
            operationId, context, requestFingerprint, handler, dependencies);
    }

    AutomationError AutomationDispatcher::decorateError(AutomationError error,
                                                        const OperationId &operationId) {
        if (error.operationId.isEmpty())
            error.operationId = operationId;
        return error;
    }

    QByteArray AutomationDispatcher::effectiveFingerprint(const CommandContext &context,
                                                          const QByteArray &requestFingerprint) {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(context.expected.documentId.toString().toUtf8());
        hash.addData("\0", 1);
        hash.addData(QByteArray::number(context.expected.revision));
        hash.addData("\0", 1);
        hash.addData(requestFingerprint);
        return hash.result();
    }

} // namespace Automation
