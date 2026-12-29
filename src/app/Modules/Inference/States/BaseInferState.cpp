#include "BaseInferState.h"
#include "Modules/Inference/InferPipeline.h"
#include "Modules/Inference/InferControllerHelper.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "Modules/Inference/Tasks/IInferTask.h"
#include <lite/PackageManager/PackageManager.h>

#include <QTimer>
#include <QDebug>
#include <QFinalState>

BaseInferState::BaseInferState(InferPipeline &pipeline, QState *parent)
    : QState(parent), m_pipeline(pipeline) {
    m_runningInferenceState = new QState(this);
    m_awaitingModelReleaseState = new QState(this);
    m_errorState = new QState(this);
    m_finalState = new QFinalState(this);

    setInitialState(m_runningInferenceState);

    connect(m_runningInferenceState, &QState::entered, this,
            &BaseInferState::onRunningInferenceStateEntered);
    connect(m_runningInferenceState, &QState::exited, this,
            &BaseInferState::onRunningInferenceStateExited);

    connect(m_awaitingModelReleaseState, &QState::entered, this,
            &BaseInferState::onAwaitingModelReleaseStateEntered);

    connect(m_errorState, &QState::entered, this, &BaseInferState::onErrorStateEntered);

    m_runningInferenceState->addTransition(this, &BaseInferState::taskSuccessWithModelLocked,
                                           m_awaitingModelReleaseState);
    m_runningInferenceState->addTransition(this, &BaseInferState::failed, m_errorState);
    m_runningInferenceState->addTransition(this, &BaseInferState::ready, m_finalState);

    m_awaitingModelReleaseState->addTransition(this, &BaseInferState::ready, m_finalState);
}

void BaseInferState::onEntry(QEvent *event) {
    qDebug() << "BaseInferState::onEntry";
    QState::onEntry(event);
}

void BaseInferState::onExit(QEvent *event) {
    qDebug() << "BaseInferState::onExit";
    QState::onExit(event);
}

void BaseInferState::onRunningInferenceStateEntered() {
    if (m_pipeline.stopped())
        return;
    qDebug() << "BaseInferState::onRunningInferenceStateEntered";
    if (currentTask) {
        currentTask->disconnect(this);
        cancelTaskInController(currentTask->id());
        currentTask = nullptr;
    }

    auto &piece = m_pipeline.piece();
    piece.acousticInferStatus = Running;
    piece.state = QString("%1.Running").arg(getStateNamePrefix());

    if (!resetState()) {
        QTimer::singleShot(0, this, [this] { emit failed(); });
        return;
    }

    m_stageSinger = piece.clip->singerInfo();
    m_retriedSession = false;
    enqueueTask();
}

void BaseInferState::enqueueTask() {
    auto *task = createTask();
    connect(
        task, &IInferTask::finished, this, [this, task] { handleTaskFinished(*task); },
        Qt::QueuedConnection);
    addTaskToController(task);
    currentTask = task;
}

void BaseInferState::onRunningInferenceStateExited() {
    qDebug() << "BaseInferState::onRunningInferenceStateExited";
    if (!currentTask)
        return;

    currentTask->disconnect(this);
    cancelTaskInController(currentTask->id());
    currentTask = nullptr;
}

void BaseInferState::onAwaitingModelReleaseStateEntered() {
    qDebug() << "BaseInferState::onAwaitingModelReleaseStateEntered";
}

void BaseInferState::onErrorStateEntered() {
    qDebug() << "BaseInferState::onErrorStateEntered";
    auto &piece = m_pipeline.piece();
    piece.acousticInferStatus = Failed;
    piece.state = QString("%1.Error").arg(getStateNamePrefix());
}

void BaseInferState::handleTaskFinished(IInferTask &task) {
    if (!currentTask || currentTask != &task) {
        qDebug() << "Ignoring finished task that is no longer current";
        return;
    }

    const auto finishCurrentTask = [this, &task] {
        if (!finishTaskInController(&task))
            qWarning() << "Failed to finish task because it is not controller queue current"
                       << "taskId:" << task.id();
        currentTask = nullptr;
    };

    if (task.terminated()) {
        qDebug() << "Task terminated, cleaning up";
        finishCurrentTask();
        return;
    }

    const bool staleSession = task.sessionReplaced();
    if (!task.success() && (!staleSession || m_retriedSession)) {
        if (staleSession)
            qWarning() << "Singer session changed again during" << getStateNamePrefix();
        finishCurrentTask();
        QTimer::singleShot(0, this, [this] { emit failed(); });
        return;
    }

    m_pipeline.setApplyContext(task.inferenceContext());
    if (staleSession) {
        // Removing the worker can synchronously cancel this run or change its inputs.
        finishCurrentTask();
        if (m_pipeline.stopped() || !m_runningInferenceState->active())
            return;
    }
    const auto gate = m_pipeline.resolveApplyContext(-1, false);
    if (gate.decision != InferenceApplyGate::Decision::Apply) {
        m_pipeline.notifyDropped(gate.reason);
        if (!staleSession)
            finishCurrentTask();
        QTimer::singleShot(0, this, [this] { emit dropped(); });
        return;
    }

    if (staleSession) {
        // An unrelated catalog change can invalidate the handle between the acoustic
        // and vocoder calls. Restart the whole stage once with a fresh model set.
        if (gate.resolution.clip->singerInfo() != m_stageSinger ||
            packageManager->findSingerByIdentifier(m_stageSinger.identifier()) != m_stageSinger) {
            qWarning() << "Singer changed during" << getStateNamePrefix();
            QTimer::singleShot(0, this, [this] { emit failed(); });
            return;
        }
        m_retriedSession = true;
        qInfo() << "Retrying" << getStateNamePrefix() << "with a fresh singer session";
        enqueueTask();
        return;
    }

    if (!validateTaskResult(&task, gate.resolution.clip)) {
        m_pipeline.notifyDropped("task-result-invalid");
        finishCurrentTask();
        QTimer::singleShot(0, this, [this] { emit dropped(); });
        return;
    }

    setTaskResultToPipeline(&task);
    finishCurrentTask();
    QTimer::singleShot(0, this, [this] { emit ready(); });
}
