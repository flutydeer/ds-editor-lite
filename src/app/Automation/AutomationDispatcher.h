#ifndef AUTOMATIONDISPATCHER_H
#define AUTOMATIONDISPATCHER_H

#include "DocumentSessionResolver.h"
#include "SingleWindowContext.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QThread>
#include <QScopedValueRollback>

#include <functional>
#include <optional>
#include <type_traits>

namespace Automation {

    class AutomationDispatcher final {
    public:
        using DocumentCommandHandler =
            std::function<AutomationResult<MutationResult>(DocumentSession &, bool validateOnly)>;

        AutomationDispatcher(IDocumentSessionResolver &documentResolver,
                             SingleWindowContext &windowContext);

        AutomationResult<DocumentVersion> validateDocumentCommand(const CommandContext &context);
        AutomationResult<DocumentVersion> admitDocumentTask(CommandContext &context);
        AutomationResult<DocumentVersion>
            documentTaskCommitVersion(const OperationId &operationId, DocumentVersion admitted,
                                      const RevisionScope &dependencies);

        void setEditConflictCheck(std::function<bool(const RevisionScope &)> check) {
            m_editConflict = std::move(check);
        }

        [[nodiscard]] bool documentCommandInProgress() const {
            return m_inDocumentCommand;
        }

        // 模型信号的同步接收者可捕获此来源，供后续异步任务使用。
        [[nodiscard]] InvocationSource currentInvocationSource() const {
            return m_invocationSource;
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchApplicationQuery(const OperationId &operationId,
                                                     Handler &&handler) {
            return runSerialized([&]() -> AutomationResult<T> {
                return decorateHandlerResult<T>(std::forward<Handler>(handler)(), operationId);
            });
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchApplicationCommand(const OperationId &operationId,
                                                       const ApplicationCommandContext &context,
                                                       Handler &&handler) {
            return runSerialized([&]() -> AutomationResult<T> {
                const QScopedValueRollback sourceScope(m_invocationSource, context.source);
                auto result = std::forward<Handler>(handler)(context.validateOnly);
                if (!result)
                    return decorateError(result.getError(), operationId);
                return result;
            });
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchDocumentQuery(const OperationId &operationId,
                                                  const DocumentId &documentId, Handler &&handler) {
            return runSerialized([&]() -> AutomationResult<T> {
                auto resolved = m_documentResolver.resolveDocument(documentId);
                if (!resolved)
                    return decorateError(resolved.getError(), operationId);
                if (resolved.get().get().lifecycleState() != DocumentLifecycleState::Active)
                    return decorateError(resolved.get().get().busyError(), operationId);
                return decorateHandlerResult<T>(
                    std::forward<Handler>(handler)(resolved.get().get()), operationId);
            });
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchGuiQuery(const OperationId &operationId,
                                             const WindowId &windowId, Handler &&handler) {
            return runSerialized([&]() -> AutomationResult<T> {
                const auto validated = m_windowContext.validateWindow(windowId);
                if (!validated)
                    return decorateError(validated.getError(), operationId);
                return decorateHandlerResult<T>(std::forward<Handler>(handler)(), operationId);
            });
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchGuiDocumentQuery(const OperationId &operationId,
                                                     const DocumentId &documentId,
                                                     const WindowId &windowId, Handler &&handler) {
            return runSerialized([&]() -> AutomationResult<T> {
                if (!m_windowContext.windowId()) {
                    const auto validated = m_windowContext.validateWindow(windowId);
                    return decorateError(validated.getError(), operationId);
                }

                auto resolved = m_documentResolver.resolveDocument(documentId);
                if (!resolved)
                    return decorateError(resolved.getError(), operationId);
                auto &session = resolved.get().get();
                if (session.lifecycleState() != DocumentLifecycleState::Active)
                    return decorateError(session.busyError(), operationId);

                const auto validated = m_windowContext.validateWindow(windowId);
                if (!validated)
                    return decorateError(validated.getError(), operationId);
                return decorateHandlerResult<T>(std::forward<Handler>(handler)(session),
                                                operationId);
            });
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchGuiCommand(const OperationId &operationId,
                                               const GuiCommandContext &context,
                                               Handler &&handler) {
            return runSerialized([&]() -> AutomationResult<T> {
                const auto validated = m_windowContext.validateWindow(context.windowId);
                if (!validated)
                    return decorateError(validated.getError(), operationId);
                const QScopedValueRollback sourceScope(m_invocationSource, context.source);
                auto result = std::forward<Handler>(handler)(context.validateOnly);
                if (!result)
                    return decorateError(result.getError(), operationId);
                return result;
            });
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchGuiDocumentCommand(const OperationId &operationId,
                                                       const GuiDocumentCommandContext &context,
                                                       Handler &&handler) {
            return runSerialized([&]() -> AutomationResult<T> {
                if (!m_windowContext.windowId()) {
                    const auto validated = m_windowContext.validateWindow(context.windowId);
                    return decorateError(validated.getError(), operationId);
                }

                auto resolved = m_documentResolver.resolveDocument(context.documentId);
                if (!resolved)
                    return decorateError(resolved.getError(), operationId);
                auto &session = resolved.get().get();
                if (session.lifecycleState() != DocumentLifecycleState::Active)
                    return decorateError(session.busyError(), operationId);
                if (context.baseRevision && session.revision() != *context.baseRevision) {
                    return decorateError(AutomationError::revisionConflict(session.documentId(),
                                                                           *context.baseRevision,
                                                                           session.revision()),
                                         operationId);
                }

                const auto validated = m_windowContext.validateWindow(context.windowId);
                if (!validated)
                    return decorateError(validated.getError(), operationId);
                const QScopedValueRollback sourceScope(m_invocationSource, context.source);
                auto result = std::forward<Handler>(handler)(session, context.validateOnly);
                if (!result)
                    return decorateError(result.getError(), operationId);
                return result;
            });
        }

        AutomationResult<MutationResult>
            dispatchDocumentCommand(const OperationId &operationId, const CommandContext &context,
                                    const DocumentCommandHandler &handler,
                                    const RevisionScope &dependencies = {});

        AutomationResult<MutationResult>
            dispatchDocumentControlCommand(const OperationId &operationId,
                                           const CommandContext &context,
                                           const DocumentCommandHandler &handler);

        AutomationResult<MutationResult>
            dispatchDocumentCommandWithoutRevisionCheck(const OperationId &operationId,
                                                        const CommandContext &context,
                                                        const DocumentCommandHandler &handler);

        AutomationResult<MutationResult> dispatchIdempotentDocumentCommand(
            const OperationId &operationId, const CommandContext &context,
            const QByteArray &requestFingerprint, const DocumentCommandHandler &handler,
            const RevisionScope &dependencies = {});

        template <typename T>
        bool releaseDocumentIdempotency(const OperationId &operationId,
                                        const CommandContext &context,
                                        const QByteArray &requestFingerprint, const T &result) {
            if (context.validateOnly || context.idempotencyKey.isEmpty())
                return false;
            return runSerialized([&] {
                auto resolved = m_documentResolver.resolveDocument(context.expected.documentId);
                if (!resolved)
                    return false;
                auto &session = resolved.get().get();
                return session.idempotencyStore().release(
                    operationId, context.idempotencyKey,
                    effectiveFingerprint(context, requestFingerprint), result);
            });
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchDocumentCommandResult(const OperationId &operationId,
                                                          const CommandContext &context,
                                                          Handler &&handler,
                                                          const RevisionScope &dependencies = {}) {
            return dispatchDocumentCommandResultImpl<T>(
                operationId, context, nullptr, CommandMode::Edit, std::forward<Handler>(handler),
                dependencies);
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchDocumentCommandResultWithoutRevisionCheck(
            const OperationId &operationId, const CommandContext &context, Handler &&handler) {
            return dispatchDocumentCommandResultImpl<T>(operationId, context, nullptr,
                                                        CommandMode::Writeback,
                                                        std::forward<Handler>(handler));
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchDocumentControlCommandResultWithoutRevisionCheck(
            const OperationId &operationId, const CommandContext &context, Handler &&handler) {
            return dispatchDocumentCommandResultImpl<T>(operationId, context, nullptr,
                                                        CommandMode::Cancellation,
                                                        std::forward<Handler>(handler));
        }

        template <typename T, typename Handler>
        AutomationResult<T> dispatchIdempotentDocumentCommandResult(
            const OperationId &operationId, const CommandContext &context,
            const QByteArray &requestFingerprint, Handler &&handler,
            const RevisionScope &dependencies = {}) {
            return dispatchDocumentCommandResultImpl<T>(
                operationId, context, &requestFingerprint, CommandMode::Edit,
                std::forward<Handler>(handler), dependencies);
        }

    private:
        enum class CommandMode { Edit, Control, Writeback, Cancellation };
        [[nodiscard]] static bool requiresPublicBusyAdmission(InvocationSource source);
        [[nodiscard]] std::optional<AutomationError>
            gestureError(const DocumentSession &session, const RevisionScope &dependencies) const;
        [[nodiscard]] std::optional<AutomationError>
            admissionError(const DocumentSession &session, const CommandContext &context,
                           CommandMode mode, const RevisionScope &dependencies) const;

        template <typename T, typename Handler>
        AutomationResult<T> dispatchDocumentCommandResultImpl(
            const OperationId &operationId, const CommandContext &context,
            const QByteArray *requestFingerprint, CommandMode mode, Handler &&handler,
            const RevisionScope &dependencies = {}) {
            if (!requestFingerprint && !context.idempotencyKey.isEmpty()) {
                return decorateError(
                    AutomationError::invalidArgument(
                        QStringLiteral("idempotency_key"),
                        QStringLiteral("Operation does not support document idempotency")),
                    operationId);
            }
            return runSerialized([&]() -> AutomationResult<T> {
                auto validated = resolveDocumentCommand(context);
                if (!validated)
                    return decorateError(validated.getError(), operationId);
                auto &session = validated.get().get();

                QByteArray fingerprint;
                if (!context.validateOnly && !context.idempotencyKey.isEmpty()) {
                    Q_ASSERT(requestFingerprint);
                    fingerprint = effectiveFingerprint(context, *requestFingerprint);
                    auto replay = session.idempotencyStore().replay<T>(
                        operationId, context.idempotencyKey, fingerprint);
                    if (!replay)
                        return decorateError(replay.getError(), operationId);
                    if (replay.get())
                        return *replay.get();
                }

                if (auto error = admissionError(session, context, mode, dependencies))
                    return decorateError(std::move(*error), operationId);

                const QScopedValueRollback commandScope(m_inDocumentCommand, true);
                const QScopedValueRollback sourceScope(m_invocationSource, context.source);
                auto result = std::forward<Handler>(handler)(session, context.validateOnly);
                if (!result)
                    return decorateError(result.getError(), operationId);

                if (!context.validateOnly && !context.idempotencyKey.isEmpty()) {
                    auto stored = session.idempotencyStore().store(
                        operationId, context.idempotencyKey, fingerprint, result.get());
                    if (!stored)
                        return decorateError(stored.getError(), operationId);
                }
                return result;
            });
        }

        AutomationResult<std::reference_wrapper<DocumentSession>>
            resolveDocumentCommand(const CommandContext &context);

        template <typename T>
        static AutomationResult<T> decorateHandlerResult(AutomationResult<T> result,
                                                         const OperationId &operationId) {
            if (!result)
                return decorateError(result.getError(), operationId);
            return result;
        }

        template <typename Callable>
        auto runSerialized(Callable &&callable) -> std::invoke_result_t<Callable> {
            using Result = std::invoke_result_t<Callable>;
            auto *application = QCoreApplication::instance();
            if (!application || application->thread() == QThread::currentThread())
                return std::forward<Callable>(callable)();

            std::optional<Result> result;
            QMetaObject::invokeMethod(
                application,
                [&result, &callable] { result.emplace(std::forward<Callable>(callable)()); },
                Qt::BlockingQueuedConnection);
            return std::move(*result);
        }

        static AutomationError decorateError(AutomationError error, const OperationId &operationId);
        static QByteArray effectiveFingerprint(const CommandContext &context,
                                               const QByteArray &requestFingerprint);

        IDocumentSessionResolver &m_documentResolver;
        SingleWindowContext &m_windowContext;
        std::function<bool(const RevisionScope &)> m_editConflict;
        bool m_inDocumentCommand = false;
        InvocationSource m_invocationSource = InvocationSource::TrustedGui;
    };

} // namespace Automation

#endif // AUTOMATIONDISPATCHER_H
