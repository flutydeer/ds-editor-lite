#ifndef INFERCONTROLLER_H
#define INFERCONTROLLER_H

#define inferController InferController::instance()

#include <lite/Core/Singleton.h>

#include <QObject>
#include <QSet>

class InferControllerPrivate;
class InferDurationTask;
class InferPitchTask;
class InferVarianceTask;
class InferAcousticTask;
class InferAcousticCacheProbeTask;
class InferPiece;
class InferPipeline;
class Task;
class Track;

namespace Automation {
    enum class InferenceStage;
}

class InferController final : public QObject {
    Q_OBJECT

public:
    LITE_SINGLETON_DECLARE_INSTANCE(InferController)
    Q_DISABLE_COPY_MOVE(InferController)

    void addInferDurationTask(InferDurationTask &task);
    void cancelInferDurationTask(int taskId);
    bool finishCurrentInferDurationTask(InferDurationTask *task = nullptr);

    void addInferPitchTask(InferPitchTask &task);
    void cancelInferPitchTask(int taskId);
    bool finishCurrentInferPitchTask(InferPitchTask *task = nullptr);

    void addInferVarianceTask(InferVarianceTask &task);
    void cancelInferVarianceTask(int taskId);
    bool finishCurrentInferVarianceTask(InferVarianceTask *task = nullptr);

    void addInferAcousticTask(InferAcousticTask &task);
    void cancelInferAcousticTask(int taskId);
    bool finishCurrentInferAcousticTask(InferAcousticTask *task = nullptr);

    void addInferAcousticCacheProbeTask(InferAcousticCacheProbeTask &task);
    void cancelInferAcousticCacheProbeTask(int taskId);
    bool finishCurrentInferAcousticCacheProbeTask(InferAcousticCacheProbeTask *task = nullptr);

    [[nodiscard]] bool hasPendingWordConversion(int clipId) const;

    void restartPieceInference(InferPiece &piece);
    [[nodiscard]] bool canStartPieceInference(const InferPiece &piece) const;
    [[nodiscard]] InferPipeline *restartPieceInference(InferPiece &piece,
                                                       Automation::InferenceStage firstStage);
    [[nodiscard]] InferPipeline *currentPipeline(const InferPiece &piece) const;
    void cancelPieceInference(int pieceId);

    // Supply a missing pipeline without resetting work shared with another consumer.
    void ensurePieceInference(InferPiece &piece);

    // Starts acoustic inference for all Pending pieces that belong to the given tracks
    // (empty list = all tracks). Idempotent: pipelines not awaiting acoustic inference
    // ignore the trigger.
    void startPendingAcousticInference(const QList<Track *> &tracks = {});

    // Suspends inference started on behalf of the given tracks (empty list = all
    // tracks): the currently running acoustic task finishes naturally, the remaining
    // Running/Pending pipelines return to the lazy probe-wait state. Mirrors what
    // playback stop does, so canceling an export behaves like stopping playback.
    void suspendPendingAcousticInference(const QList<Track *> &tracks = {});

signals:
    void wordConversionChanged();

private:
    explicit InferController(QObject *parent = nullptr);
    ~InferController() override;

    Q_DECLARE_PRIVATE(InferController)
    InferControllerPrivate *d_ptr;
};



#endif // INFERCONTROLLER_H
