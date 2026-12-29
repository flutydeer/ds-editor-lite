#ifndef INFERCONTROLLERPRIVATE_H
#define INFERCONTROLLERPRIVATE_H

#include "Controller/ModelChangeHandler.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "Model/AppStatus/AppStatus.h"
#include <lite/Tasking/TaskQueue.h>
#include "Modules/Inference/EditSessionManager.h"
#include "Modules/Inference/Models/InferenceTaskContext.h"
#include "Modules/Inference/Models/PhonemeNameResult.h"
#include "Modules/Inference/Models/PronunciationFetchResult.h"
#include "Tasks/InferAcousticTask.h"
#include "Tasks/InferAcousticCacheProbeTask.h"
#include "Tasks/InferDurationTask.h"
#include "Tasks/InferPitchTask.h"
#include "Tasks/InferVarianceTask.h"
#include "Global/PlaybackGlobal.h"
#include "Global/AppOptionsGlobal.h"

#include <QList>
#include <QPointer>
#include <QHash>
#include <QSet>
#include <QStringList>

class GetPronunciationTask;
class GetPhonemeNameTask;
class InferController;
class InferPipeline;

namespace Automation {
    enum class InferenceStage;
}

class InferControllerPrivate final : public ModelChangeHandler {
    Q_OBJECT
    Q_DECLARE_PUBLIC(InferController)

public:
    explicit InferControllerPrivate(InferController *q) : ModelChangeHandler(q), q_ptr(q) {};

public slots:
    void onModuleStatusChanged(AppStatus::ModuleType module, AppStatus::ModuleStatus status);
    void onEditingChanged(AppStatus::EditObjectType type);
    void onEditSessionEnded(const EditSession &session, EditSessionEndReason reason);
    void onInferOptionChanged(AppOptionsGlobal::Option option);
    void onPlaybackStatusChanged(PlaybackGlobal::PlaybackStatus status);
    void onPlaybackPositionChanged(double tick);

protected:
    void handleModelChanged() override;
    void handleStructureChanged(const Clip *changedClip) override;
    void handleTempoChanged() override;
    void handleClipPropertyChanged(Clip *clip) override;
    void handleTrackInserted(Track *track) override;
    void handleTrackRemoved(Track *track) override;
    void handleSingingClipInserted(SingingClip *clip) override;
    void handleSingingClipRemoved(SingingClip *clip) override;
    void handlePiecesChanged(const PieceList &newPieces, const PieceList &discardedPieces,
                             SingingClip *clip) override;
    void handleNoteChanged(SingingClip::NoteChangeType type, const QList<Note *> &notes,
                           SingingClip *clip) override;
    void handleParamChanged(ParamInfo::Name name, Param::Type type, SingingClip *clip) override;
    void handleVoiceContextChanged(const VoiceContextChange &change, SingingClip *clip) override;

public:
    void handleLanguageModuleStatusChanged(AppStatus::ModuleStatus status);
    void syncSingerSessions();
    void handleGetPronTaskFinished(GetPronunciationTask &task);
    void handleGetPhoneTaskFinished(GetPhonemeNameTask &task);

    enum class ClipInferenceStartStage { Pronunciation, Phoneme };

    bool allRequiredModulesReady() const;
    bool canStartClipInference(const SingingClip &clip) const;
    bool hasPendingPronunciation(int clipId) const;
    bool hasPendingWordConversion(int clipId) const;
    void refreshClipTiming(SingingClip &clip, const QList<TempoChangeRange> &ranges);
    void ensureClipInferenceStarted(
        SingingClip &clip, ClipInferenceStartStage stage = ClipInferenceStartStage::Pronunciation);
    void scheduleRetryAllSingingClips();
    void retryAllSingingClips();

    void createAndRunGetPronTask(const SingingClip &clip);
    void createAndRunGetPhoneTask(const SingingClip &clip);

    void createPipeline(InferPiece &piece, bool acousticInferenceRequested = false);
    InferPipeline *createPipeline(InferPiece &piece, bool acousticInferenceRequested,
                                  Automation::InferenceStage firstStage);
    void handlePipelineDropped(InferPipeline *pipeline, const QString &reason);

    void reset();

    void cancelAllInferTasks();

    void cancelClipRelatedTasks(const SingingClip *clip);
    void cancelPieceRelatedTasks(int pieceId);

    enum class PendingApplyResult { Applied, Dropped, Deferred };

    struct PendingPronunciationApply {
        InferenceTaskContext context;
        QList<PronunciationFetchResult> pronunciations;
    };

    struct PendingPhonemeNameApply {
        InferenceTaskContext context;
        QList<PhonemeNameResult> phonemeNames;
    };

    PendingApplyResult tryApplyPronunciation(const InferenceTaskContext &context,
                                             const QList<PronunciationFetchResult> &pronunciations,
                                             const QString &phase);
    PendingApplyResult tryApplyPhonemeName(const InferenceTaskContext &context,
                                           const QList<PhonemeNameResult> &phonemeNames,
                                           const QString &phase);
    void storePendingPronunciationApply(const InferenceTaskContext &context,
                                        const QList<PronunciationFetchResult> &pronunciations);
    void storePendingPhonemeNameApply(const InferenceTaskContext &context,
                                      const QList<PhonemeNameResult> &phonemeNames);
    void flushPendingApplies(const EditSession &session, EditSessionEndReason reason);
    void clearAllPendingApplies(const QString &reason);
    void clearPendingForClip(int clipId, const QString &reason);

    void refreshPlaybackWindow(double pos);
    void suspendPendingAcousticPipelines(const QSet<Track *> &tracks = {});
    Track *pipelineTrack(const InferPipeline *pipeline) const;

    AppStatus::EditObjectType m_lastEditObjectType = AppStatus::EditObjectType::None;

    TaskQueue<GetPronunciationTask> m_getPronTasks;
    TaskQueue<GetPhonemeNameTask> m_getPhoneTasks;
    TaskQueue<InferDurationTask> m_inferDurTasks;
    TaskQueue<InferPitchTask> m_inferPitchTasks;
    TaskQueue<InferVarianceTask> m_inferVarianceTasks;
    TaskQueue<InferAcousticTask> m_inferAcousticTasks;
    TaskQueue<InferAcousticCacheProbeTask> m_inferAcousticCacheProbeTasks;

    QHash<int, int> m_clipStartTicks;
    QHash<int, ClipInferenceStartStage> m_scheduledClipStarts;
    QHash<int, QSet<int>> m_preservedOriginalPronunciations;
    QHash<int, PendingPronunciationApply> m_pendingPronunciationApplies;
    QHash<int, PendingPhonemeNameApply> m_pendingPhonemeNameApplies;

    QList<InferPipeline *> m_inferPipelines;
    QList<QPointer<InferPiece>> m_playbackRecoveryPieces;
    bool m_playbackRecoveryScheduled = false;

    bool m_autoStartAcousticInfer = true;
    bool m_retryAllScheduled = false;

private:
    InferController *q_ptr = nullptr;
};


#endif // INFERCONTROLLERPRIVATE_H
