#ifndef TASK_H
#define TASK_H

#include <atomic>
#include <cstdint>
#include <exception>
#include <type_traits>
#include <utility>

#include <QObject>
#include <QRunnable>
#include <QReadWriteLock>
#include <QThread>

#include "TaskGlobal.h"
#include <lite/Core/UniqueObject.h>
#include <lite/Support/ObjectContext.h>

class TaskStatus {
public:
    int id = -1;
    int progress = 0;
    int maximum = 100;
    int minimum = 0;
    bool isIndetermine = false;
    TaskGlobal::Status runningStatus = TaskGlobal::Normal;
    QString title = "Task";
    QString message = "Message";
};

class Task : public QObject, public QRunnable, public UniqueObject {
    Q_OBJECT
public:
    enum Flags : uint8_t {
        TaskStarted = 1 << 0,
        TaskAbortRequested = 1 << 1,
        TaskStopped = 1 << 2,
    };
    using FlagType = std::underlying_type_t<Flags>;

    explicit Task(QObject *parent = nullptr) : QObject(parent) {
        ObjectContext::bind(this);
        setAutoDelete(false);
    }

    explicit Task(int id, QObject *parent = nullptr) : QObject(parent), UniqueObject(id) {
        ObjectContext::bind(this);
        setAutoDelete(false);
    }

    virtual void terminate() {
        setFlag(TaskAbortRequested);
    }

    [[nodiscard]] bool started() const {
        return checkFlag(TaskStarted);
    }

    bool stopped() const {
        return checkFlag(TaskStopped);
    }

    bool terminated() const {
        return checkFlag(TaskAbortRequested);
    }

    int priority() const {
        return m_priority.load(std::memory_order_acquire);
    }

    void setPriority(const int priority) {
        m_priority.store(priority, std::memory_order_release);
    }

    [[nodiscard]] TaskStatus status() const {
        const QReadLocker lock(&m_statusLock);
        return m_status;
    }

    // An exception is a failed run, independent of cooperative cancellation.
    [[nodiscard]] QString exceptionMessage() const {
        const QReadLocker lock(&m_statusLock);
        return m_exceptionMessage;
    }

    void setStatus(const TaskStatus &status) {
        {
            const QWriteLocker lock(&m_statusLock);
            m_status = status;
        }
        emit statusUpdated(status);
    }

signals:
    void statusUpdated(const TaskStatus &status);
    void finished();

protected:
    virtual void runTask() = 0;

    bool isTerminateRequested() const {
        return checkFlag(TaskAbortRequested);
    }

    std::atomic<int> m_priority{0};

private:
    friend class TaskManager;

    bool checkFlag(const FlagType flag) const {
        return m_taskFlags.load(std::memory_order_acquire) & flag;
    }

    void setFlag(const FlagType flag) {
        m_taskFlags.fetch_or(flag, std::memory_order_release);
    }

    void unsetFlag(const FlagType flag) {
        m_taskFlags.fetch_and(~flag, std::memory_order_release);
    }

    void reportException(QString message) {
        if (message.isEmpty())
            message = tr("Unexpected error in background task");
        TaskStatus failed;
        {
            const QWriteLocker lock(&m_statusLock);
            m_exceptionMessage = std::move(message);
            m_status.runningStatus = TaskGlobal::Error;
            m_status.isIndetermine = false;
            m_status.message = m_exceptionMessage;
            failed = m_status;
        }
        qCritical("Unhandled exception in task '%s': %s", qPrintable(failed.title),
                  qPrintable(failed.message));
        emit statusUpdated(failed);
    }

    void run() override {
        const SingletonRegistry::Scope scope(m_context);
        // CAS
        FlagType expected = m_taskFlags.load(std::memory_order_acquire);
        FlagType desired;

        do {
            if (expected & TaskStarted) {
                return;
            }
            desired = expected | TaskStarted;
        } while (!m_taskFlags.compare_exchange_weak(expected, desired, std::memory_order_acq_rel,
                                                    std::memory_order_acquire));

        try {
            runTask();
        } catch (const std::exception &error) {
            reportException(QString::fromUtf8(error.what()));
        } catch (...) {
            reportException({});
        }
        const auto publishCompletion = [this] {
            const SingletonRegistry::Scope scope(m_context);
            setFlag(TaskStopped);
            emit finished();
        };
        // Cleanup must not delete a task while another thread is still emitting its completion.
        if (QThread::currentThread() == thread())
            publishCompletion();
        else
            QMetaObject::invokeMethod(this, publishCompletion, Qt::QueuedConnection);
    }

    SingletonRegistry::Context m_context = SingletonRegistry::current();
    TaskStatus m_status;
    QString m_exceptionMessage;
    mutable QReadWriteLock m_statusLock;
    std::atomic<FlagType> m_taskFlags{0};
};

#endif // TASK_H
