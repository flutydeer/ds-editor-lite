#include "TaskWindow.h"
#include "AppContext.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "UI/Quick/TaskAppearance.h"

#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Tasking/Task.h>
#include <lite/Tasking/TaskManager.h>

#include <QAbstractListModel>
#include <QEvent>
#include <QGuiApplication>

namespace {
    class TaskListModel final : public QAbstractListModel {
    public:
        explicit TaskListModel(QObject *parent) : QAbstractListModel(parent) {
            for (auto *task : taskManager->tasks())
                insertTask(task, rowCount());
            connect(taskManager, &TaskManager::taskChanged, this,
                    [this](TaskManager::TaskChangeType change, Task *task, qsizetype row) {
                        const auto position = static_cast<int>(row);
                        if (change == TaskManager::Added)
                            insertTask(task, position);
                        else
                            removeTask(position);
                    });
        }

        int rowCount(const QModelIndex &parent = {}) const override {
            return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
        }

        QHash<int, QByteArray> roleNames() const override {
            return {{Title, "taskTitle"},        {Message, "taskMessage"},
                    {Range, "taskRange"},        {Progress, "taskProgress"},
                    {Indeterminate, "taskBusy"}, {Status, "runningStatus"}};
        }

        QVariant data(const QModelIndex &index, int role) const override {
            if (!checkIndex(index,
                            CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
                return {};
            const auto &row = m_rows.at(index.row());
            const auto &status = row.status;
            switch (role) {
                case Title:
                    return row.projectName.isEmpty()
                               ? status.title
                               : QStringLiteral("%1 \u2014 %2").arg(row.projectName, status.title);
                case Message:
                    return status.message;
                case Range:
                    return QPointF(status.minimum, status.maximum);
                case Progress:
                    return status.progress;
                case Indeterminate:
                    return status.isIndetermine;
                case Status:
                    return int(status.runningStatus);
                default:
                    return {};
            }
        }

    private:
        enum Role { Title = Qt::UserRole + 1, Message, Range, Progress, Indeterminate, Status };

        struct Row {
            QString projectName;
            TaskStatus status;
            QMetaObject::Connection statusUpdates;
        };

        void insertTask(Task *task, int row) {
            QString projectName;
            {
                const SingletonRegistry::Scope scope(ObjectContext::of(task));
                if (const auto *workflow = AppContext::instance<DocumentWorkflowController>())
                    projectName = workflow->projectName();
            }
            beginInsertRows({}, row, row);
            m_rows.insert(row, {projectName, task->status(), {}});
            endInsertRows();

            const QPersistentModelIndex entry(index(row, 0));
            m_rows[row].statusUpdates =
                connect(task, &Task::statusUpdated, this, [this, entry](const TaskStatus &status) {
                    if (entry.isValid())
                        updateStatus(entry, status);
                });
            // A running task can publish another status while its row is inserted.
            updateStatus(entry, task->status());
        }

        void updateStatus(const QModelIndex &entry, const TaskStatus &status) {
            m_rows[entry.row()].status = status;
            emit dataChanged(entry, entry);
        }

        void removeTask(int row) {
            beginRemoveRows({}, row, row);
            disconnect(m_rows.at(row).statusUpdates);
            m_rows.removeAt(row);
            endRemoveRows();
        }

        QList<Row> m_rows;
    };
}

TaskWindow::TaskWindow(QWindow *owner) {
    ObjectContext::bind(this);
    setFlags(Qt::Tool);
    setTransientParent(owner);
    if (owner)
        setIcon(owner->icon());
    retranslateUi();
    auto *model = new TaskListModel(this);
    auto *appearance = new TaskAppearance(*this);
    const auto updateColors = [this, appearance] {
        setColor(appearance->colors().value(QStringLiteral("surface.window")).value<QColor>());
        if (isVisible())
            WindowFrameUtils::applyFrameEffects(*this);
    };
    updateColors();
    connect(appearance, &TaskAppearance::appearanceChanged, this, updateColors);
    setResizeMode(SizeRootObjectToView);
    setInitialProperties({{"taskModel", QVariant::fromValue<QAbstractItemModel *>(model)},
                          {"appearance", QVariant::fromValue(appearance)}});
    setSource(QUrl(QStringLiteral("qrc:/ui/TaskList.qml")));
    if (!rootObject())
        qFatal("The background task list could not be loaded");
    resize(360, 480);
}

bool TaskWindow::event(QEvent *event) {
    const bool handled = QQuickView::event(event);
    if (event->type() == QEvent::LanguageChange)
        retranslateUi();
    return handled;
}

void TaskWindow::showEvent(QShowEvent *event) {
    QQuickView::showEvent(event);
    WindowFrameUtils::applyFrameEffects(*this);
}

void TaskWindow::retranslateUi() {
    setTitle(tr("Background Tasks - %1").arg(QGuiApplication::applicationDisplayName()));
}
