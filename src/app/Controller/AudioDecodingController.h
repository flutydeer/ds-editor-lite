#ifndef AUDIODECODINGCONTROLLER_H
#define AUDIODECODINGCONTROLLER_H

#define audioDecodingController AudioDecodingController::instance()

#include <lite/Core/Singleton.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include "Global/AppGlobal.h"
#include "Automation/AutomationTypes.h"

#include <QObject>
#include <QPointer>
#include <QHash>
#include <QString>

#include <functional>

class AudioClip;
class DecodeAudioTask;
class ResolveAudioPathTask;

class AudioDecodingController final : public QObject {
    Q_OBJECT

private:
    explicit AudioDecodingController(QObject *parent = nullptr);
    ~AudioDecodingController() override;

public:
    LITE_SINGLETON_DECLARE_INSTANCE(AudioDecodingController)
    Q_DISABLE_COPY_MOVE(AudioDecodingController)

    void setNotifier(std::function<void(const QString &)> notifier);

public slots:
    void onModelChanged();
    void onTrackChanged(AppModel::TrackChangeType type, qsizetype index, const Track *track);
    void onClipChanged(Track::ClipChangeType type, Clip *clip);

public:
    // Cascading resolution: use filePath's directory as the candidate and try to resolve all
    // still-missing audio clips (matched by file name + sha512; missing items without sha512 do not
    // participate). Called after the user manually relinks one file, to recover other files moved
    // to the same directory. Hits adopt the new path SILENTLY (no undo entry, no dirty flag) — by
    // design, undo boundaries follow "could the content have changed": a manual relink is an edit
    // (unverified user choice, undoable), while a sha512-verified hit is mathematically the
    // original file, a fact correction with no user intent to revert. Undoing a manual relink
    // therefore does NOT roll back cascade hits it triggered
    void resolveMissingClipsNear(const QString &filePath);

    // Includes resolution retries, decode and results waiting to be applied.
    [[nodiscard]] bool hasPendingLoad(int clipId) const;

    // The waveform keeps the Missing placeholder while a previously missing file is retried.
    [[nodiscard]] AppGlobal::AudioClipLoadState loadState(const AudioClip *clip) const;

signals:
    // A task started or finished, even if the visible placeholder stayed the same.
    void loadActivityChanged(int clipId);

    // Emitted only when a clip's derived load state actually changes. Views cannot derive the
    // edges from Clip signals: a decode starts without touching the model and finishes by writing
    // audioInfo, and a resolution starts on a clip whose PathStatus is still the default.
    void loadStateChanged(int clipId, AppGlobal::AudioClipLoadState state);

    // Emitted when cascading resolution recovers a clip (the missing-media dialog refreshes its
    // row)
    void clipRelocated(int clipId, const QString &newPath);

    // Emitted for interactive requests when all path resolution has finished.
    // missingClipIds / unconfirmedClipIds are clips that need a user decision;
    // autoRelocatedCount is the number of clips relocated automatically (hash verified)
    void resolveSessionFinished(const QList<int> &missingClipIds,
                                const QList<int> &unconfirmedClipIds, int autoRelocatedCount);

private:
    QList<DecodeAudioTask *> m_tasks;
    QList<ResolveAudioPathTask *> m_resolveTasks;

    // Work in flight for one clip. The two kinds are tracked side by side because a
    // resolution hit hands off to a decode inside the same commit: dropping the resolution
    // entry before the decode is registered would let the load state dip back to Loaded for an
    // instant. The task id remains valid after the worker has released the file.
    struct InFlight {
        Automation::TaskId decode;
        Automation::TaskId resolve;

        [[nodiscard]] bool any() const {
            return !decode.isNull() || !resolve.isNull();
        }
    };

    QHash<int, InFlight> m_inFlightByClip;
    // Last state reported through loadStateChanged, so refreshLoadState only emits real edges
    QHash<int, AppGlobal::AudioClipLoadState> m_lastLoadState;

    // Aggregated path resolution state during project load (D6: notify once the counter reaches
    // zero)
    int m_pendingResolveCount = 0;
    QList<int> m_missingClipIds;
    QList<int> m_unconfirmedClipIds;
    int m_autoRelocatedCount = 0;
    quint64 m_modelChangeEpoch = 0;
    std::function<void(const QString &)> m_notifier;

    // 路径回写同步触发 sourceChanged，后续任务沿用原检查的交互策略。
    struct SourceChangeContext {
        QPointer<AudioClip> clip;
        bool interactive = false;
    };

    SourceChangeContext m_sourceChangeContext;

    void startDecodingOrResolving(AudioClip *clip, bool forceDecode, bool interactive);
    void createAndStartTask(AudioClip *clip, bool interactive);
    void createAndStartResolveTask(AudioClip *clip, bool interactive);
    void connectClip(AudioClip *clip);
    void startDecodingAndResolving(bool interactive);
    void handleTaskFinished(DecodeAudioTask *task, bool interactive);
    // One handler for both resolution passes, because they differ only in which results they
    // accept and how they report (see ResolveAudioPathTask::Mode)
    void handleResolveTaskFinished(ResolveAudioPathTask *task, bool interactive);
    void finishResolveIfSessionDone();

    // In-flight bookkeeping. Each begin/end pair mutates the clip's entry and then refreshes the
    // derived load state, so the emitted edges follow the derived value rather than the order in
    // which the tasks happen to start and stop.
    void beginDecode(int clipId, DecodeAudioTask *task);
    void endDecode(int clipId, const Automation::TaskId &task);
    void beginResolve(int clipId, ResolveAudioPathTask *task);
    void endResolve(int clipId, const Automation::TaskId &task);
    void refreshLoadState(int clipId);

    void terminateTaskByClipId(int clipId);
};

#endif // AUDIODECODINGCONTROLLER_H
