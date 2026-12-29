#ifndef DOCUMENTTASKCOMPLETION_H
#define DOCUMENTTASKCOMPLETION_H

#include <lite/Tasking/Task.h>
#include <lite/Tasking/TaskManager.h>
#include <QPointer>
#include <QScopeGuard>

#include <utility>

namespace DocumentTaskCompletion {
    inline auto cancellation(Task *task) {
        return [guard = QPointer(task)] {
            if (guard)
                guard->terminate();
        };
    }

    // Task publishes finished on its owning thread in the originating document context.
    // Keep cleanup bound to the worker itself, even when its business receiver disappears.
    template <typename TaskType, typename Consume>
    void start(TaskType *task, QObject *receiver, Consume consume) {
        QObject::connect(task, &Task::finished, task,
                         [task, guard = QPointer(receiver), consume = std::move(consume)] {
                             const auto cleanup = qScopeGuard([task] {
                                 taskManager->removeTask(task);
                                 task->deleteLater();
                             });
                             if (guard)
                                 consume(task);
                         });
        taskManager->addAndStartTask(task);
    }
}

#endif // DOCUMENTTASKCOMPLETION_H
