#ifndef DS_EDITOR_LITE_PROBEACOUSTICCACHESTATE_H
#define DS_EDITOR_LITE_PROBEACOUSTICCACHESTATE_H

#include "Modules/Inference/Tasks/InferAcousticCacheProbeTask.h"

#include <QPointer>
#include <QState>

class InferPipeline;

class ProbeAcousticCacheState final : public QState {
    Q_OBJECT

public:
    explicit ProbeAcousticCacheState(InferPipeline &pipeline, QState *parent = nullptr);
    ~ProbeAcousticCacheState() override = default;

signals:
    void cacheHit();
    void cacheMissWithLazyInference();
    void cacheMissWithImmediateInference();
    void dropped();

private:
    using Transition = void (ProbeAcousticCacheState::*)();

    void onEntry(QEvent *event) override;
    void onExit(QEvent *event) override;
    void handleTaskFinished(InferAcousticCacheProbeTask &task);
    void cancelCurrentTask();
    void postTransition(Transition transition, quint64 generation);

    InferPipeline &m_pipeline;
    QPointer<InferAcousticCacheProbeTask> m_currentTask;
    quint64 m_generation = 0;
};

#endif // DS_EDITOR_LITE_PROBEACOUSTICCACHESTATE_H
