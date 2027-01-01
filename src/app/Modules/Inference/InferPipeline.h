#ifndef DS_EDITOR_LITE_INFERPIPELINE_H
#define DS_EDITOR_LITE_INFERPIPELINE_H

#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include "Models/InferenceTaskContext.h"
#include "Models/InferInputNote.h"
#include "Models/InferParamCurve.h"
#include "Tasks/InferVarianceTask.h"
#include "Utils/InferenceApplyGate.h"

#include "Global/AppOptionsGlobal.h"

#include <QObject>
#include <QStateMachine>

class InferDurationTask;
class InferDurationState;
class UpdateDurationState;
class InferPitchState;
class UpdatePitchState;
class InferVarianceState;
class UpdateVarianceState;
class ProbeAcousticCacheState;
class AwaitingInferAcousticState;
class AwaitingEditSessionApplyState;
class InferAcousticState;
class UpdateAcousticState;
class PlaybackReadyState;
class QFinalState;

namespace Automation {
    enum class InferenceStage;
}

class InferPipeline : public QObject {
    Q_OBJECT

public:
    explicit InferPipeline(InferPiece &piece, bool acousticInferenceRequested = false);
    ~InferPipeline() override;
    [[nodiscard]] int pieceId() const;
    [[nodiscard]] int clipId() const;
    void run();
    void run(Automation::InferenceStage firstStage);
    void stop();
    [[nodiscard]] bool stopped() const;
    [[nodiscard]] bool shouldStartAcousticInference() const;
    void clearAcousticInferenceRequest();
    [[nodiscard]] InferPiece &piece() const;
    void notifyDropped(const QString &reason);

    [[nodiscard]] const InferenceTaskContext &applyContext() const;
    void setApplyContext(const InferenceTaskContext &context);
    void clearApplyContext();

    struct ApplyGateResult {
        InferenceApplyGate::Decision decision = InferenceApplyGate::Decision::Drop;
        InferenceTaskResolution resolution;
        QString reason;
    };

    [[nodiscard]] ApplyGateResult resolveApplyContext(qsizetype expectedNoteCount = -1,
                                                      bool checkEditSession = true) const;

    [[nodiscard]] const QList<InferInputNote> &durationResult() const;
    void setDurationResult(const QList<InferInputNote> &result);

    [[nodiscard]] const InferParamCurve &pitchResult() const;
    void setPitchResult(const InferParamCurve &result);

    [[nodiscard]] const InferVarianceTask::InferVarianceResult &varianceResult() const;
    void setVarianceResult(const InferVarianceTask::InferVarianceResult &result);

    [[nodiscard]] const QString &acousticResult() const;
    void setAcousticResult(const QString &result);

public slots:
    // User edited
    void onExpressivenessChanged();
    void onPitchChanged();
    void onVarianceChanged();
    void onTimelineChanged();

    void notifyPlaybackStarted();
    void notifyPlaybackSuspended();

signals:
    void dropped(const QString &reason, int pieceId, const QString &taskType);
    void inputsInvalidated();

private slots:
    // Inference options changed
    void onAppOptionsChanged(const AppOptionsGlobal::Option option);

private:
    // Params
    Q_SIGNAL void expressivenessChanged();
    Q_SIGNAL void pitchChanged();
    Q_SIGNAL void varianceChanged();
    Q_SIGNAL void timelineChanged();

    // Inference Options
    Q_SIGNAL void pitchStepsChanged();
    Q_SIGNAL void varianceStepsChanged();
    Q_SIGNAL void acousticStepsChanged();
    Q_SIGNAL void acousticDepthChanged();
    Q_SIGNAL void lazyInferAcousticTurnedOff();
    Q_SIGNAL void inferenceOptionsChanged();

    // Events
    Q_SIGNAL void pieceRemoved();
    Q_SIGNAL void playbackStarted();
    Q_SIGNAL void playbackSuspended();
    Q_SIGNAL void appModelUnlocked();

    void initStates();
    void initTransitions();
    void initDurationTransitions();
    void initPitchTransitions();
    void initVarianceTransitions();
    void initProbeAcousticCacheTransitions();
    void initAwaitingInferAcousticTransitions();
    void initAcousticTransitions();
    void initPlaybackReadyTransitions();

    InferPiece &m_piece;
    bool m_acousticInferenceRequested = false;
    bool m_stopped = false;

    QStateMachine stateMachine;
    QFinalState *finalState{};
    InferDurationState *inferDurationState{};
    UpdateDurationState *updateDurationState{};
    AwaitingEditSessionApplyState *awaitingDurationApplyState{};
    InferPitchState *inferPitchState{};
    UpdatePitchState *updatePitchState{};
    AwaitingEditSessionApplyState *awaitingPitchApplyState{};
    InferVarianceState *inferVarianceState{};
    UpdateVarianceState *updateVarianceState{};
    AwaitingEditSessionApplyState *awaitingVarianceApplyState{};
    ProbeAcousticCacheState *probeAcousticCacheState{};
    AwaitingInferAcousticState *awaitingInferAcousticState{};
    InferAcousticState *inferAcousticState{};
    UpdateAcousticState *updateAcousticState{};
    AwaitingEditSessionApplyState *awaitingAcousticApplyState{};
    PlaybackReadyState *playbackReadyState{};

    QList<InferInputNote> m_durationResult;
    InferParamCurve m_pitchResult;
    InferVarianceTask::InferVarianceResult m_varianceResult;
    QString m_acousticResult;
    InferenceTaskContext m_applyContext;
};

#endif // DS_EDITOR_LITE_INFERPIPELINE_H
