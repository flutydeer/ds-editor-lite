#include "TaskDialog.h"

#include <lite/Tasking/Task.h>
#include <lite/Tasking/TaskManager.h>

TaskDialog::TaskDialog(Task *task, const bool cancellable, const bool canHide, WindowDialogs::Owner parent)
    : ProgressDialog(cancellable, canHide, parent), m_task(task) {
    if (!m_task)
        return;

    connect(m_task, &Task::statusUpdated, this, &TaskDialog::onStatusUpdated);
    connect(m_task, &Task::finished, this, [this] { accept(); }, Qt::QueuedConnection);
    onStatusUpdated(m_task->status());
}

void TaskDialog::onCanceled() {
    if (m_cancelCallback)
        m_cancelCallback();
    else if (m_task)
        taskManager->terminateTask(m_task);
    ProgressDialog::onCanceled();
}

void TaskDialog::showForTask(Task &task, WindowDialogs::Owner owner, std::function<void()> cancel) {
    auto *dialog = new TaskDialog(&task, true, true, owner);
    dialog->m_cancelCallback = std::move(cancel);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    connect(&task, &QObject::destroyed, dialog, &QObject::deleteLater);
    dialog->show();
}

void TaskDialog::onStatusUpdated(const TaskStatus &status) {
    setHeading(status.title);
    setDescription(status.message);
    setProgressRange(status.minimum, status.maximum);
    setProgressValue(status.progress);
    setProgressIndeterminate(status.isIndetermine);
    setProgressStatus(status.runningStatus);
}
