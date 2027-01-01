#include "AutomationTaskManager.h"
#include "OperationIds.h"

#include <algorithm>
#include <utility>

namespace Automation {

    namespace {

        struct RemovedTaskCallbacks {
            AutomationTaskSnapshot snapshot;
            AutomationTaskManager::CancelCallback cancel;
            AutomationTaskManager::UnsuccessfulCallback unsuccessful;
            AutomationTaskManager::TerminalCallback terminal;
        };

        void notifyRemovedTasks(const QList<RemovedTaskCallbacks> &removedTasks) {
            for (const auto &removed : removedTasks) {
                if (removed.cancel)
                    removed.cancel();
                if (removed.unsuccessful)
                    removed.unsuccessful(removed.snapshot);
                if (removed.terminal)
                    removed.terminal(removed.snapshot);
            }
        }

    } // namespace

    AutomationTaskSnapshot AutomationTaskManager::createTask(OperationId operationId,
                                                             DocumentVersion baseDocument,
                                                             std::optional<ObjectRef> target,
                                                             CancelCallback cancelCallback,
                                                             QString createdByClientId) {
        return createTask(std::move(operationId), std::move(baseDocument), std::move(target),
                          std::move(cancelCallback), std::move(createdByClientId), {});
    }

    AutomationTaskSnapshot AutomationTaskManager::createTask(
        OperationId operationId, DocumentVersion baseDocument, std::optional<ObjectRef> target,
        CancelCallback cancelCallback, QString createdByClientId, QJsonObject metadata) {
        AutomationTaskSnapshot snapshot;
        snapshot.taskId = TaskId::create();
        snapshot.operationId = std::move(operationId);
        snapshot.scope = AutomationTaskScope::Document;
        snapshot.baseDocument = std::move(baseDocument);
        snapshot.target = std::move(target);
        snapshot.createdByClientId = std::move(createdByClientId);
        snapshot.metadata = std::move(metadata);

        const QMutexLocker locker(&m_mutex);
        m_records.insert(snapshot.taskId, {snapshot, std::move(cancelCallback)});
        return snapshot;
    }

    AutomationTaskSnapshot AutomationTaskManager::createApplicationTask(
        OperationId operationId, CancelCallback cancelCallback, QString createdByClientId,
        QJsonObject metadata) {
        AutomationTaskSnapshot snapshot;
        snapshot.taskId = TaskId::create();
        snapshot.operationId = std::move(operationId);
        snapshot.scope = AutomationTaskScope::Application;
        snapshot.createdByClientId = std::move(createdByClientId);
        snapshot.metadata = std::move(metadata);

        const QMutexLocker locker(&m_mutex);
        m_records.insert(snapshot.taskId, {snapshot, std::move(cancelCallback)});
        return snapshot;
    }

    bool AutomationTaskManager::setUnsuccessfulCallback(const TaskId &taskId,
                                                        UnsuccessfulCallback callback) {
        const QMutexLocker locker(&m_mutex);
        auto it = m_records.find(taskId);
        if (it == m_records.end() || isTerminal(it->snapshot.state))
            return false;
        it->unsuccessful = std::move(callback);
        return true;
    }

    bool AutomationTaskManager::setTerminalCallback(const TaskId &taskId,
                                                    TerminalCallback callback) {
        std::optional<AutomationTaskSnapshot> completed;
        {
            const QMutexLocker locker(&m_mutex);
            auto it = m_records.find(taskId);
            if (it == m_records.end())
                return false;
            if (isTerminal(it->snapshot.state))
                completed = it->snapshot;
            else
                it->terminal = std::move(callback);
        }
        if (completed && callback)
            callback(*completed);
        return true;
    }

    AutomationResult<AutomationTaskSnapshot>
        AutomationTaskManager::get(const DocumentId &documentId, const TaskId &taskId) const {
        const QMutexLocker locker(&m_mutex);
        return findLocked(documentId, taskId);
    }

    bool AutomationTaskManager::addTerminalCallback(const TaskId &id, TerminalCallback callback) {
        QMutexLocker lock(&m_mutex);
        auto it = m_records.find(id);
        if (it == m_records.end())
            return false;
        if (isTerminal(it->snapshot.state)) {
            const auto snapshot = it->snapshot;
            lock.unlock();
            callback(snapshot);
        } else if (it->terminal) {
            it->terminal = [previous = std::move(it->terminal),
                            callback = std::move(callback)](const auto &snapshot) {
                previous(snapshot);
                callback(snapshot);
            };
        } else
            it->terminal = std::move(callback);
        return true;
    }

    void AutomationTaskManager::observePublicOpen(const DocumentId &documentId,
                                                  const TaskId &taskId) {
        const QMutexLocker lock(&m_mutex);
        auto record = m_records.find(taskId);
        if (record == m_records.end() || !record->publicOpenAddress.isNull() ||
            record->snapshot.operationId != OperationIds::documents::open ||
            record->snapshot.baseDocument.documentId != documentId)
            return;
        record->publicOpenAddress = documentId;
        if (isTerminal(record->snapshot.state))
            retainOpenResultLocked(*record);
    }

    void AutomationTaskManager::retainOpenResultLocked(const Record &record) {
        if (record.publicOpenAddress.isNull())
            return;
        m_completedOpens.append({record.publicOpenAddress, record.snapshot});
        if (m_completedOpens.size() > MaximumRetainedDocumentTasks)
            m_completedOpens.removeFirst();
    }

    std::optional<AutomationTaskSnapshot>
        AutomationTaskManager::completedOpen(const DocumentId &documentId,
                                             const TaskId &taskId) const {
        const QMutexLocker lock(&m_mutex);
        for (const auto &entry : m_completedOpens) {
            if (entry.admittedDocument == documentId && entry.snapshot.taskId == taskId)
                return entry.snapshot;
        }
        return std::nullopt;
    }

    AutomationResult<AutomationTaskSnapshot>
        AutomationTaskManager::getApplication(const TaskId &taskId) const {
        const QMutexLocker locker(&m_mutex);
        return findApplicationLocked(taskId);
    }

    QList<AutomationTaskSnapshot> AutomationTaskManager::list(const DocumentId &documentId) const {
        const QMutexLocker locker(&m_mutex);
        QList<AutomationTaskSnapshot> result;
        for (const auto &record : m_records) {
            if (record.snapshot.baseDocument.documentId == documentId)
                result.append(record.snapshot);
        }
        std::sort(result.begin(), result.end(), [](const auto &left, const auto &right) {
            return left.taskId.toString() < right.taskId.toString();
        });
        return result;
    }

    QList<AutomationTaskSnapshot> AutomationTaskManager::listApplication() const {
        const QMutexLocker locker(&m_mutex);
        QList<AutomationTaskSnapshot> result;
        for (const auto &record : m_records) {
            if (record.snapshot.scope == AutomationTaskScope::Application)
                result.append(record.snapshot);
        }
        std::sort(result.begin(), result.end(), [](const auto &left, const auto &right) {
            return left.taskId.toString() < right.taskId.toString();
        });
        return result;
    }

    AutomationResult<AutomationTaskSnapshot>
        AutomationTaskManager::requestCancel(const DocumentId &documentId, const TaskId &taskId) {
        CancelCallback cancelCallback;
        AutomationTaskSnapshot snapshot;
        {
            const QMutexLocker locker(&m_mutex);
            auto found = findLocked(documentId, taskId);
            if (!found)
                return found.getError();
            auto it = m_records.find(taskId);
            if (isTerminal(it->snapshot.state) ||
                it->snapshot.state == AutomationTaskState::CancelRequested) {
                return it->snapshot;
            }
            if (it->snapshot.state == AutomationTaskState::Committing)
                return notCancelable(taskId);
            it->snapshot.state = AutomationTaskState::CancelRequested;
            it->snapshot.cancelable = false;
            snapshot = it->snapshot;
            cancelCallback = it->cancel;
        }
        if (cancelCallback)
            cancelCallback();
        return snapshot;
    }

    AutomationResult<AutomationTaskSnapshot>
        AutomationTaskManager::requestCancelApplication(const TaskId &taskId) {
        CancelCallback cancelCallback;
        AutomationTaskSnapshot snapshot;
        {
            const QMutexLocker locker(&m_mutex);
            auto found = findApplicationLocked(taskId);
            if (!found)
                return found.getError();
            auto it = m_records.find(taskId);
            if (isTerminal(it->snapshot.state) ||
                it->snapshot.state == AutomationTaskState::CancelRequested) {
                return it->snapshot;
            }
            if (it->snapshot.state == AutomationTaskState::Committing)
                return notCancelable(taskId);
            it->snapshot.state = AutomationTaskState::CancelRequested;
            it->snapshot.cancelable = false;
            snapshot = it->snapshot;
            cancelCallback = it->cancel;
        }
        if (cancelCallback)
            cancelCallback();
        return snapshot;
    }

    AutomationResult<bool> AutomationTaskManager::beginCommitting(const TaskId &taskId) {
        UnsuccessfulCallback unsuccessful;
        TerminalCallback terminal;
        std::optional<AutomationTaskSnapshot> snapshot;
        {
            const QMutexLocker locker(&m_mutex);
            auto it = m_records.find(taskId);
            if (it == m_records.end())
                return AutomationError::taskNotFound(taskId);
            if (it->snapshot.state == AutomationTaskState::CancelRequested) {
                it->snapshot.state = AutomationTaskState::Canceled;
                it->snapshot.cancelable = false;
                // Moving a std::function may leave its captures in the retained task record.
                unsuccessful = std::exchange(it->unsuccessful, {});
                terminal = std::exchange(it->terminal, {});
                snapshot = it->snapshot;
                if (it->snapshot.scope == AutomationTaskScope::Application)
                    retainTerminalApplicationLocked(taskId);
                else
                    retainTerminalDocumentLocked(taskId);
            } else {
                if (it->snapshot.state != AutomationTaskState::Queued &&
                    it->snapshot.state != AutomationTaskState::Running) {
                    return notCancelable(taskId);
                }
                it->snapshot.state = AutomationTaskState::Committing;
                it->snapshot.cancelable = false;
                return true;
            }
        }
        if (unsuccessful)
            unsuccessful(*snapshot);
        if (terminal)
            terminal(*snapshot);
        return false;
    }

    bool AutomationTaskManager::markRunning(const TaskId &taskId) {
        const QMutexLocker locker(&m_mutex);
        auto it = m_records.find(taskId);
        if (it == m_records.end() || it->snapshot.state != AutomationTaskState::Queued)
            return false;
        it->snapshot.state = AutomationTaskState::Running;
        return true;
    }

    bool AutomationTaskManager::updateProgress(const TaskId &taskId,
                                               AutomationTaskProgress progress, QString message) {
        const QMutexLocker locker(&m_mutex);
        auto it = m_records.find(taskId);
        if (it == m_records.end() || isTerminal(it->snapshot.state) ||
            it->snapshot.state == AutomationTaskState::Committing)
            return false;
        it->snapshot.progress = std::move(progress);
        it->snapshot.message = std::move(message);
        return true;
    }

    bool AutomationTaskManager::succeed(const TaskId &taskId, MutationResult mutation) {
        TerminalCallback terminal;
        AutomationTaskSnapshot snapshot;
        {
            const QMutexLocker locker(&m_mutex);
            auto it = m_records.find(taskId);
            if (it == m_records.end() || it->snapshot.scope != AutomationTaskScope::Document ||
                it->snapshot.state != AutomationTaskState::Committing) {
                return false;
            }
            it->snapshot.state = AutomationTaskState::Succeeded;
            it->snapshot.cancelable = false;
            it->snapshot.mutation = std::move(mutation);
            it->snapshot.error.reset();
            it->unsuccessful = {};
            terminal = std::exchange(it->terminal, {});
            snapshot = it->snapshot;
            retainTerminalDocumentLocked(taskId);
        }
        if (terminal)
            terminal(snapshot);
        return true;
    }

    bool AutomationTaskManager::succeedApplication(const TaskId &taskId, QJsonObject result) {
        TerminalCallback terminal;
        AutomationTaskSnapshot snapshot;
        {
            const QMutexLocker locker(&m_mutex);
            auto it = m_records.find(taskId);
            if (it == m_records.end() || it->snapshot.scope != AutomationTaskScope::Application ||
                it->snapshot.state != AutomationTaskState::Committing) {
                return false;
            }
            it->snapshot.state = AutomationTaskState::Succeeded;
            it->snapshot.cancelable = false;
            it->snapshot.applicationResult = std::move(result);
            it->snapshot.error.reset();
            it->unsuccessful = {};
            terminal = std::exchange(it->terminal, {});
            snapshot = it->snapshot;
            retainTerminalApplicationLocked(taskId);
        }
        if (terminal)
            terminal(snapshot);
        return true;
    }

    bool AutomationTaskManager::fail(const TaskId &taskId, AutomationError error) {
        UnsuccessfulCallback unsuccessful;
        TerminalCallback terminal;
        AutomationTaskSnapshot snapshot;
        {
            const QMutexLocker locker(&m_mutex);
            auto it = m_records.find(taskId);
            if (it == m_records.end() || isTerminal(it->snapshot.state))
                return false;
            it->snapshot.state = AutomationTaskState::Failed;
            it->snapshot.cancelable = false;
            it->snapshot.error = std::move(error);
            unsuccessful = std::exchange(it->unsuccessful, {});
            terminal = std::exchange(it->terminal, {});
            snapshot = it->snapshot;
            if (it->snapshot.scope == AutomationTaskScope::Application)
                retainTerminalApplicationLocked(taskId);
            else
                retainTerminalDocumentLocked(taskId);
        }
        if (unsuccessful)
            unsuccessful(snapshot);
        if (terminal)
            terminal(snapshot);
        return true;
    }

    bool AutomationTaskManager::cancel(const TaskId &taskId) {
        UnsuccessfulCallback unsuccessful;
        TerminalCallback terminal;
        AutomationTaskSnapshot snapshot;
        {
            const QMutexLocker locker(&m_mutex);
            auto it = m_records.find(taskId);
            if (it == m_records.end() || isTerminal(it->snapshot.state) ||
                it->snapshot.state == AutomationTaskState::Committing) {
                return false;
            }
            it->snapshot.state = AutomationTaskState::Canceled;
            it->snapshot.cancelable = false;
            unsuccessful = std::exchange(it->unsuccessful, {});
            terminal = std::exchange(it->terminal, {});
            snapshot = it->snapshot;
            if (it->snapshot.scope == AutomationTaskScope::Application)
                retainTerminalApplicationLocked(taskId);
            else
                retainTerminalDocumentLocked(taskId);
        }
        if (unsuccessful)
            unsuccessful(snapshot);
        if (terminal)
            terminal(snapshot);
        return true;
    }

    bool AutomationTaskManager::isCancellationRequested(const TaskId &taskId) const {
        const QMutexLocker locker(&m_mutex);
        const auto it = m_records.constFind(taskId);
        return it != m_records.cend() && it->snapshot.state == AutomationTaskState::CancelRequested;
    }

    void AutomationTaskManager::discardDocumentGeneration(const DocumentId &documentId) {
        QList<RemovedTaskCallbacks> removedTasks;
        {
            const QMutexLocker locker(&m_mutex);
            for (auto it = m_records.begin(); it != m_records.end();) {
                if (it->snapshot.baseDocument.documentId != documentId) {
                    ++it;
                    continue;
                }
                if (!isTerminal(it->snapshot.state)) {
                    const auto shouldCancel = it->snapshot.state != AutomationTaskState::Committing;
                    it->snapshot.state = AutomationTaskState::Canceled;
                    it->snapshot.cancelable = false;
                    it->snapshot.error.reset();
                    retainOpenResultLocked(*it);
                    removedTasks.append({it->snapshot,
                                         shouldCancel ? std::move(it->cancel) : CancelCallback{},
                                         std::exchange(it->unsuccessful, {}),
                                         std::exchange(it->terminal, {})});
                }
                it = m_records.erase(it);
            }
            m_terminalDocumentOrder.remove(documentId);
        }
        notifyRemovedTasks(removedTasks);
    }

    void AutomationTaskManager::replaceDocumentGeneration(const DocumentId &oldDocumentId,
                                                          const DocumentVersion &newDocument,
                                                          const TaskId &preservedTaskId) {
        QList<RemovedTaskCallbacks> removedTasks;
        {
            const QMutexLocker locker(&m_mutex);
            for (auto it = m_records.begin(); it != m_records.end();) {
                if (it->snapshot.baseDocument.documentId != oldDocumentId) {
                    ++it;
                    continue;
                }
                if (!preservedTaskId.isNull() && it.key() == preservedTaskId) {
                    it->snapshot.baseDocument = newDocument;
                    ++it;
                    continue;
                }
                if (!isTerminal(it->snapshot.state)) {
                    const auto shouldCancel = it->snapshot.state != AutomationTaskState::Committing;
                    it->snapshot.state = AutomationTaskState::Canceled;
                    it->snapshot.cancelable = false;
                    it->snapshot.error.reset();
                    retainOpenResultLocked(*it);
                    removedTasks.append({it->snapshot,
                                         shouldCancel ? std::move(it->cancel) : CancelCallback{},
                                         std::exchange(it->unsuccessful, {}),
                                         std::exchange(it->terminal, {})});
                }
                it = m_records.erase(it);
            }
            m_terminalDocumentOrder.remove(oldDocumentId);
        }
        notifyRemovedTasks(removedTasks);
    }

    qsizetype AutomationTaskManager::size() const {
        const QMutexLocker locker(&m_mutex);
        return m_records.size();
    }

    bool AutomationTaskManager::isTerminal(const AutomationTaskState state) {
        return state == AutomationTaskState::Succeeded || state == AutomationTaskState::Failed ||
               state == AutomationTaskState::Canceled;
    }

    AutomationError AutomationTaskManager::notCancelable(const TaskId &taskId) {
        AutomationError error;
        error.code = AutomationErrorCode::OperationNotCancelable;
        error.taskId = taskId;
        error.message = QStringLiteral("Automation task can no longer be canceled");
        return error;
    }

    void AutomationTaskManager::retainTerminalDocumentLocked(const TaskId &taskId) {
        const auto record = m_records.constFind(taskId);
        if (record == m_records.cend())
            return;
        retainOpenResultLocked(*record);
        auto &order = m_terminalDocumentOrder[record->snapshot.baseDocument.documentId];
        order.append(taskId);
        while (order.size() > MaximumRetainedDocumentTasks)
            m_records.remove(order.takeFirst());
    }

    void AutomationTaskManager::retainTerminalApplicationLocked(const TaskId &taskId) {
        m_terminalApplicationOrder.append(taskId);
        while (m_terminalApplicationOrder.size() > MaximumRetainedApplicationTasks)
            m_records.remove(m_terminalApplicationOrder.takeFirst());
    }

    AutomationResult<AutomationTaskSnapshot>
        AutomationTaskManager::findLocked(const DocumentId &documentId,
                                          const TaskId &taskId) const {
        const auto it = m_records.constFind(taskId);
        if (it == m_records.cend())
            return AutomationError::taskNotFound(taskId);
        if (it->snapshot.scope != AutomationTaskScope::Document)
            return AutomationError::taskNotFound(taskId);
        if (it->snapshot.baseDocument.documentId != documentId)
            return AutomationError::documentChanged(documentId,
                                                    it->snapshot.baseDocument.documentId);
        return it->snapshot;
    }

    AutomationResult<AutomationTaskSnapshot>
        AutomationTaskManager::findApplicationLocked(const TaskId &taskId) const {
        const auto it = m_records.constFind(taskId);
        if (it == m_records.cend() || it->snapshot.scope != AutomationTaskScope::Application)
            return AutomationError::taskNotFound(taskId);
        return it->snapshot;
    }

} // namespace Automation
