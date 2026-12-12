#ifndef TASKDIALOG_H
#define TASKDIALOG_H

#include "ProgressDialog.h"

#include <QPointer>
#include <functional>

class TaskStatus;
class Task;

class TaskDialog : public ProgressDialog {
    Q_OBJECT

public:
    explicit TaskDialog(Task *task = nullptr, bool cancellable = true, bool canHide = true,
                        WindowDialogs::Owner parent = nullptr);

    static void showForTask(Task &task, WindowDialogs::Owner owner = {},
                            std::function<void()> cancel = {});

private:
    void onCanceled() override;

private slots:
    void onStatusUpdated(const TaskStatus &status);

private:
    QPointer<Task> m_task;
    std::function<void()> m_cancelCallback;
};

#endif // TASKDIALOG_H
