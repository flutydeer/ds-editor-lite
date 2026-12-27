#include "ProbeAcousticCacheState.h"

#include "Modules/Inference/InferController.h"
#include "Modules/Inference/InferControllerHelper.h"
#include "Modules/Inference/InferenceAutomationBridge.h"
#include "Modules/Inference/InferPipeline.h"

#include <QDebug>
#include <QTimer>

namespace Helper = InferControllerHelper;

ProbeAcousticCacheState::ProbeAcousticCacheState(InferPipeline &pipeline, QState *parent)
    : QState(parent), m_pipeline(pipeline) {
}

void ProbeAcousticCacheState::onEntry(QEvent *event) {
    if (m_pipeline.stopped())
        return;
    qDebug() << "ProbeAcousticCacheState::onEntry";
    QState::onEntry(event);

    cancelCurrentTask();

    auto &piece = m_pipeline.piece();
    piece.acousticInferStatus = Pending;
    piece.state = QString("Acoustic.CacheProbe");
    Automation::InferenceMutationRequest request;
    request.kind = Automation::InferenceMutationKind::ResetStage;
    request.clipId = Automation::ClipId(piece.clipId());
    request.pieceId = Automation::PieceId(piece.id());
    request.stage = Automation::InferenceStage::Acoustic;
    const auto reset = InferenceAutomationBridge::executeCurrent(request);
    if (!reset) {
        m_pipeline.notifyDropped(InferenceAutomationBridge::dropReason(reset.getError()));
        postTransition(&ProbeAcousticCacheState::dropped, m_generation);
        return;
    }
    m_pipeline.setAcousticResult({});

    const auto input = Helper::buildInferAcousticInput(piece, piece.clip->singerIdentifier());
    auto *task = new InferAcousticCacheProbeTask(input);
    connect(
        task, &InferAcousticCacheProbeTask::finished, this,
        [this, task] { handleTaskFinished(*task); }, Qt::QueuedConnection);
    m_currentTask = task;
    inferController->addInferAcousticCacheProbeTask(*task);
}

void ProbeAcousticCacheState::onExit(QEvent *event) {
    qDebug() << "ProbeAcousticCacheState::onExit";
    ++m_generation;
    cancelCurrentTask();
    QState::onExit(event);
}

void ProbeAcousticCacheState::postTransition(Transition transition, quint64 generation) {
    // An edit can re-enter this state between retiring the task and delivering its result.
    QTimer::singleShot(0, this, [this, transition, generation] {
        if (generation == m_generation)
            (this->*transition)();
    });
}

void ProbeAcousticCacheState::handleTaskFinished(InferAcousticCacheProbeTask &task) {
    if (!m_currentTask || m_currentTask != &task) {
        qDebug() << "Ignoring acoustic cache probe that is no longer current";
        return;
    }

    const auto finishCurrentTask = [this, &task](Transition next = nullptr) {
        const auto generation = m_generation;
        m_currentTask = nullptr;
        if (!inferController->finishCurrentInferAcousticCacheProbeTask(&task)) {
            qWarning() << "Failed to finish acoustic cache probe because it is not current"
                       << "taskId:" << task.id();
        }
        if (next)
            postTransition(next, generation);
    };

    if (task.terminated()) {
        finishCurrentTask();
        return;
    }

    if (!task.success()) {
        m_pipeline.notifyDropped("cache-probe-failed");
        finishCurrentTask(&ProbeAcousticCacheState::dropped);
        return;
    }

    m_pipeline.setApplyContext(task.inferenceContext());
    const auto gate = m_pipeline.resolveApplyContext(-1, false);
    if (gate.decision != InferenceApplyGate::Decision::Apply) {
        m_pipeline.notifyDropped(gate.reason);
        finishCurrentTask(&ProbeAcousticCacheState::dropped);
        return;
    }

    if (task.cacheHit()) {
        m_pipeline.setAcousticResult(task.result());
        finishCurrentTask(&ProbeAcousticCacheState::cacheHit);
    } else if (m_pipeline.shouldStartAcousticInference()) {
        finishCurrentTask(&ProbeAcousticCacheState::cacheMissWithImmediateInference);
    } else {
        finishCurrentTask(&ProbeAcousticCacheState::cacheMissWithLazyInference);
    }
}

void ProbeAcousticCacheState::cancelCurrentTask() {
    if (!m_currentTask)
        return;

    m_currentTask->disconnect(this);
    inferController->cancelInferAcousticCacheProbeTask(m_currentTask->id());
    m_currentTask = nullptr;
}
