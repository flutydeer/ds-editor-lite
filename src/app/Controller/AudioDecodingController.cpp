#include "AudioDecodingController.h"

#include <QFileInfo>
#include <QTimer>
#include <QScopeGuard>
#include <QScopedValueRollback>

#include <optional>
#include <utility>

#include <TalcsFormat/FormatManager.h>

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/OperationIds.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowPathUtils.h"
#include "Controller/Tasks/AudioTaskResult.h"
#include "Controller/Tasks/DocumentTaskCompletion.h"
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include "Modules/Audio/AudioContext.h"
#include <lite/Tasking/TaskManager.h>
#include "Tasks/DecodeAudioTask.h"
#include "Tasks/ResolveAudioPathTask.h"

namespace {
    Automation::CoreRuntime *automationRuntime() {
        return AppContext::instance<Automation::CoreRuntime>();
    }

    bool interactiveAudioCheck() {
        auto *runtime = automationRuntime();
        return runtime && runtime->dispatcher().currentInvocationSource() ==
                              Automation::InvocationSource::TrustedGui;
    }

    bool isLoadableAudioPath(const QString &path) {
        const QFileInfo file(path);
        return file.isAbsolute() && file.isFile();
    }

    Automation::AutomationError audioPathNotFound(const Automation::OperationId &operationId) {
        return {
            .code = Automation::AutomationErrorCode::FileNotFound,
            .message = QStringLiteral("No matching audio file was found"),
            .operationId = operationId,
        };
    }

}

AudioDecodingController::AudioDecodingController(QObject *parent) : QObject(parent) {
}

AudioDecodingController::~AudioDecodingController() = default;

LITE_SINGLETON_IMPLEMENT_INSTANCE(AudioDecodingController)

void AudioDecodingController::setNotifier(std::function<void(const QString &)> notifier) {
    m_notifier = std::move(notifier);
}

bool AudioDecodingController::hasPendingLoad(const int clipId) const {
    return m_inFlightByClip.contains(clipId);
}

AppGlobal::AudioClipLoadState AudioDecodingController::loadState(const AudioClip *clip) const {
    if (!clip)
        return AppGlobal::AudioClipLoadState::Loaded;
    // A file the resolver already proved missing keeps its permanent hint while later cascade
    // retries run, otherwise every retry over an already-missing clip would flash the loading
    // placeholder back in.
    if (clip->pathStatus() == AudioClip::PathStatus::Missing)
        return AppGlobal::AudioClipLoadState::Missing;
    if (hasPendingLoad(clip->id()))
        return AppGlobal::AudioClipLoadState::Loading;
    return AppGlobal::AudioClipLoadState::Loaded;
}

void AudioDecodingController::beginDecode(const int clipId, DecodeAudioTask *task) {
    m_inFlightByClip[clipId].decode = task->automationTaskId;
    refreshLoadState(clipId);
    emit loadActivityChanged(clipId);
}

void AudioDecodingController::endDecode(const int clipId, const Automation::TaskId &task) {
    const auto it = m_inFlightByClip.find(clipId);
    // A superseded task (relink or undo while its predecessor was in flight) finishes later and
    // must not clear the state its successor just raised.
    if (it == m_inFlightByClip.end() || it->decode != task)
        return;
    it->decode = {};
    if (!it->any())
        m_inFlightByClip.erase(it);
    refreshLoadState(clipId);
    emit loadActivityChanged(clipId);
}

void AudioDecodingController::beginResolve(const int clipId, ResolveAudioPathTask *task) {
    m_inFlightByClip[clipId].resolve = task->automationTaskId;
    refreshLoadState(clipId);
    emit loadActivityChanged(clipId);
}

void AudioDecodingController::endResolve(const int clipId, const Automation::TaskId &task) {
    const auto it = m_inFlightByClip.find(clipId);
    if (it == m_inFlightByClip.end() || it->resolve != task)
        return;
    it->resolve = {};
    if (!it->any())
        m_inFlightByClip.erase(it);
    refreshLoadState(clipId);
    emit loadActivityChanged(clipId);
}

void AudioDecodingController::refreshLoadState(const int clipId) {
    const auto *clip = qobject_cast<const AudioClip *>(appModel->findClipById(clipId));
    if (!clip) {
        // The clip is gone (removed, or the document was replaced): forget its last state rather
        // than reporting one for an id that no longer exists.
        m_lastLoadState.remove(clipId);
        return;
    }
    const auto state = loadState(clip);
    const auto it = m_lastLoadState.constFind(clipId);
    if (it != m_lastLoadState.constEnd() && it.value() == state)
        return;
    m_lastLoadState.insert(clipId, state);
    emit loadStateChanged(clipId, state);
}

void AudioDecodingController::onModelChanged() {
    // Terminate all decoding tasks
    for (const auto task : m_tasks) {
        taskManager->terminateTask(task);
    }
    for (const auto task : m_resolveTasks) {
        taskManager->terminateTask(task);
    }
    // The clips those tasks described are gone with the replaced document. Their completion slots
    // still run later and must not report a state change for an unrelated new clip with the same
    // id, so drop both maps without emitting.
    m_inFlightByClip.clear();
    m_lastLoadState.clear();

    // Reset aggregated path resolution state
    m_pendingResolveCount = 0;
    m_missingClipIds.clear();
    m_unconfirmedClipIds.clear();
    m_autoRelocatedCount = 0;

    for (const auto track : appModel->tracks()) {
        connect(track, &Track::clipChanged, this, &AudioDecodingController::onClipChanged);
        for (const auto clip : track->clips()) {
            if (clip->clipType() == Clip::Audio)
                connectClip(static_cast<AudioClip *>(clip));
        }
    }

    // Document identity is committed after the model replacement signal, so defer until the
    // current event-loop iteration finishes before resolving project-relative audio paths.
    const auto modelChangeEpoch = ++m_modelChangeEpoch;
    const auto interactive = interactiveAudioCheck();
    QTimer::singleShot(0, this, [this, modelChangeEpoch, interactive] {
        if (modelChangeEpoch == m_modelChangeEpoch)
            startDecodingAndResolving(interactive);
    });
}

void AudioDecodingController::startDecodingAndResolving(const bool interactive) {
    for (const auto track : appModel->tracks()) {
        for (const auto clip : track->clips()) {
            if (clip->clipType() != Clip::Audio)
                continue;
            startDecodingOrResolving(static_cast<AudioClip *>(clip), true, interactive);
        }
    }
}

void AudioDecodingController::onTrackChanged(const AppModel::TrackChangeType type,
                                             const qsizetype index, const Track *track) {
    Q_UNUSED(index);
    if (type == AppModel::Insert) {
        connect(track, &Track::clipChanged, this, &AudioDecodingController::onClipChanged);
        for (auto *clip : track->clips()) {
            if (clip->clipType() != Clip::Audio)
                continue;
            auto *audioClip = static_cast<AudioClip *>(clip);
            connectClip(audioClip);
            startDecodingOrResolving(audioClip, false, interactiveAudioCheck());
        }
    } else if (type == AppModel::Remove) {
        disconnect(track, nullptr, this, nullptr);
        for (auto *clip : track->clips()) {
            if (clip->clipType() == Clip::Audio) {
                disconnect(static_cast<AudioClip *>(clip), nullptr, this, nullptr);
                terminateTaskByClipId(clip->id());
            }
        }
    }
}

void AudioDecodingController::onClipChanged(const Track::ClipChangeType type, Clip *clip) {
    if (type == Track::Inserted) {
        if (clip->clipType() == Clip::Audio) {
            const auto audioClip = static_cast<AudioClip *>(clip);
            connectClip(audioClip);
            startDecodingOrResolving(audioClip, false, interactiveAudioCheck());
        }
    } else if (type == Track::Removed) {
        if (clip->clipType() == Clip::Audio) {
            disconnect(static_cast<AudioClip *>(clip), nullptr, this, nullptr);
            terminateTaskByClipId(clip->id());
        }
    }
}

void AudioDecodingController::connectClip(AudioClip *clip) {
    // Re-decode the waveform after relink/replace (including undo)
    connect(clip, &AudioClip::sourceChanged, this, [clip, this] {
        terminateTaskByClipId(clip->id());
        auto *runtime = automationRuntime();
        if (!runtime)
            return;
        const auto interactive = m_sourceChangeContext.clip == clip
                                     ? m_sourceChangeContext.interactive
                                     : interactiveAudioCheck();
        startDecodingOrResolving(clip, true, interactive);
    });
    // PathStatus is written from more than one place (resolution, the audio resource check, undo
    // of a path edit), so re-derive the load state on every change instead of making each writer
    // remember to refresh it.
    connect(clip, &AudioClip::pathStatusChanged, this,
            [this, clipId = clip->id()](const AudioClip::PathStatus) { refreshLoadState(clipId); });
}

void AudioDecodingController::startDecodingOrResolving(AudioClip *clip, const bool forceDecode,
                                                       const bool interactive) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    if (isLoadableAudioPath(clip->path())) {
        if (forceDecode || clip->audioInfo().peakCache.isEmpty() ||
            clip->pathStatus() != AudioClip::PathStatus::Normal)
            createAndStartTask(clip, interactive);
        return;
    }
    m_pendingResolveCount++;
    createAndStartResolveTask(clip, interactive);
}

void AudioDecodingController::createAndStartTask(AudioClip *clip, const bool interactive) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    auto decodeTask = new DecodeAudioTask;
    decodeTask->clipId = clip->id();
    Track *track = nullptr;
    appModel->findClipById(clip->id(), track);
    decodeTask->trackId = track ? track->id() : -1;
    decodeTask->documentVersion = runtime->documentVersion();
    decodeTask->assetSnapshot = Automation::audioAssetSnapshotDto(*clip);
    decodeTask->path = decodeTask->assetSnapshot.path;
    decodeTask->workspace = decodeTask->assetSnapshot.formatData;

    QVariant userData;
    QDataStream o(
        QByteArray::fromBase64(decodeTask->workspace.value("userData").toString().toLatin1()));
    o >> userData;
    const auto entryClassName = decodeTask->workspace.value("entryClassName").toString();
    decodeTask->io = AudioContext::instance()->formatManager()->getFormatLoad(
        decodeTask->path, userData, entryClassName);
    const auto automationTask = runtime->automationTasks().createTask(
        Automation::OperationIds::audio_clips::apply_decode_cache, decodeTask->documentVersion,
        Automation::ObjectRef{Automation::ObjectKind::Clip, decodeTask->clipId},
        DocumentTaskCompletion::cancellation(decodeTask));
    decodeTask->automationTaskId = automationTask.taskId;
    runtime->automationTasks().markRunning(automationTask.taskId);

    m_tasks.append(decodeTask);
    beginDecode(clip->id(), decodeTask);
    DocumentTaskCompletion::start(decodeTask, this, [this, interactive](auto *done) {
        handleTaskFinished(done, interactive);
    });
}

void AudioDecodingController::createAndStartResolveTask(AudioClip *clip, const bool interactive) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const auto resolveTask = new ResolveAudioPathTask;
    resolveTask->clipId = clip->id();
    Track *track = nullptr;
    appModel->findClipById(clip->id(), track);
    resolveTask->trackId = track ? track->id() : -1;
    resolveTask->documentVersion = runtime->documentVersion();
    resolveTask->assetSnapshot = Automation::audioAssetSnapshotDto(*clip);
    resolveTask->originalPath = resolveTask->assetSnapshot.path;
    resolveTask->relativeDir = resolveTask->assetSnapshot.pathInfo.relativeDir;
    resolveTask->fileName = QFileInfo(resolveTask->assetSnapshot.path).fileName();
    resolveTask->expectedSha512 = resolveTask->assetSnapshot.pathInfo.sha512;
    resolveTask->referenceDir = clip->referenceDirectory();
    const auto projectPath = runtime->documentPath();
    resolveTask->projectDir =
        projectPath.isEmpty() ? QString{} : QFileInfo(projectPath).absolutePath();
    const auto automationTask = runtime->automationTasks().createTask(
        Automation::OperationIds::audio_clips::apply_resolved_path, resolveTask->documentVersion,
        Automation::ObjectRef{Automation::ObjectKind::Clip, resolveTask->clipId},
        DocumentTaskCompletion::cancellation(resolveTask));
    resolveTask->automationTaskId = automationTask.taskId;
    runtime->automationTasks().markRunning(automationTask.taskId);

    m_resolveTasks.append(resolveTask);
    beginResolve(clip->id(), resolveTask);
    DocumentTaskCompletion::start(resolveTask, this, [this, interactive](auto *done) {
        handleResolveTaskFinished(done, interactive);
    });
}

void AudioDecodingController::handleResolveTaskFinished(ResolveAudioPathTask *task,
                                                        const bool interactive) {
    m_resolveTasks.removeOne(task);
    auto *runtime = automationRuntime();
    if (!runtime)
        return;

    using Result = ResolveAudioPathTask::Result;
    const AudioTaskResult job(*task);
    runtime->whenDocumentIdle(
        job.version.documentId, this,
        [this, runtime, job, interactive, result = task->result, path = task->resolvedPath,
         projectDir = task->projectDir,
         cascade = task->mode == ResolveAudioPathTask::Mode::Cascade] {
            if (!cascade && m_pendingResolveCount > 0)
                --m_pendingResolveCount;
            // A hit starts the decode inside the commit. Keep Loading until the handoff.
            const auto finish = qScopeGuard([&] {
                endResolve(job.clipId, job.id);
                if (!cascade && runtime->documentVersion().documentId == job.version.documentId)
                    finishResolveIfSessionDone();
            });
            auto &tasks = runtime->automationTasks();
            const auto operation = Automation::OperationIds::audio_clips::apply_resolved_path;
            if (!job.available(*runtime, operation))
                return;
            if (m_inFlightByClip.value(job.clipId).resolve != job.id) {
                tasks.cancel(job.id);
                return;
            }
            auto *target = qobject_cast<AudioClip *>(appModel->findClipById(job.clipId));
            if (cascade && result != Result::HitSibling) {
                tasks.fail(job.id, audioPathNotFound(operation));
                return;
            }
            if (!cascade && target) {
                const auto &currentPath = runtime->documentPath();
                const auto currentDir =
                    currentPath.isEmpty() ? QString{} : QFileInfo(currentPath).absolutePath();
                const auto current = Automation::audioAssetSnapshotDto(*target);
                if (!DocumentWorkflowPathUtils::projectPathsEqual(projectDir, currentDir) ||
                    current.pathInfo.relativeDir != job.asset.pathInfo.relativeDir ||
                    current.pathInfo.sha512 != job.asset.pathInfo.sha512) {
                    tasks.cancel(job.id);
                    if (current.sourceGeneration == job.asset.sourceGeneration &&
                        current.path == job.asset.path)
                        startDecodingOrResolving(target, true, interactive);
                    return;
                }
            }

            const auto apply = [&](const Automation::CommandContext &command) {
                const auto clip = Automation::ClipId(job.clipId);
                if (result == Result::Miss)
                    return runtime->project().setAudioClipPathStatus(
                        command, clip, job.asset, AudioClip::PathStatus::Missing);
                const auto status = result == Result::HitUnconfirmed
                                        ? AudioClip::PathStatus::Unconfirmed
                                        : AudioClip::PathStatus::Normal;
                return runtime->project().applyResolvedAudioPath(command, clip, job.asset, path,
                                                                 status);
            };
            const QScopedValueRollback sourceChangeScope(m_sourceChangeContext,
                                                         SourceChangeContext{target, interactive});
            const auto failure =
                result == Result::Miss ? std::optional(audioPathNotFound(operation)) : std::nullopt;
            if (!job.commit(*runtime, apply, failure))
                return;
            if (cascade) {
                emit clipRelocated(job.clipId, path);
            } else if (interactive) {
                if (result == Result::HitUnconfirmed)
                    m_unconfirmedClipIds.append(job.clipId);
                else if (result == Result::Miss)
                    m_missingClipIds.append(job.clipId);
                else
                    ++m_autoRelocatedCount;
            }
        });
}

void AudioDecodingController::finishResolveIfSessionDone() {
    if (m_pendingResolveCount > 0)
        return;
    if (m_missingClipIds.isEmpty() && m_unconfirmedClipIds.isEmpty() && m_autoRelocatedCount == 0)
        return;

    if (m_missingClipIds.isEmpty() && m_unconfirmedClipIds.isEmpty() && m_notifier) {
        m_notifier(tr("%L1 audio file(s) relocated automatically").arg(m_autoRelocatedCount));
    }

    emit resolveSessionFinished(m_missingClipIds, m_unconfirmedClipIds, m_autoRelocatedCount);
    m_missingClipIds.clear();
    m_unconfirmedClipIds.clear();
    m_autoRelocatedCount = 0;
}

void AudioDecodingController::resolveMissingClipsNear(const QString &filePath) {
    const auto candidateDir = QFileInfo(filePath).absolutePath();
    const auto interactive = interactiveAudioCheck();
    auto *runtime = automationRuntime();
    if (candidateDir.isEmpty() || !runtime)
        return;

    for (const auto track : appModel->tracks()) {
        for (const auto clip : track->clips()) {
            if (clip->clipType() != Clip::Audio)
                continue;
            const auto audioClip = static_cast<AudioClip *>(clip);
            if (audioClip->pathStatus() != AudioClip::PathStatus::Missing)
                continue;
            // Without sha512 the identity cannot be verified; skip cascading, user must relink
            // manually
            if (audioClip->pathInfo().sha512.isEmpty())
                continue;

            const auto resolveTask = new ResolveAudioPathTask;
            resolveTask->mode = ResolveAudioPathTask::Mode::Cascade;
            resolveTask->clipId = audioClip->id();
            resolveTask->trackId = track->id();
            resolveTask->documentVersion = runtime->documentVersion();
            resolveTask->assetSnapshot = Automation::audioAssetSnapshotDto(*audioClip);
            resolveTask->originalPath = resolveTask->assetSnapshot.path;
            resolveTask->relativeDir = {};
            resolveTask->fileName = QFileInfo(resolveTask->assetSnapshot.path).fileName();
            resolveTask->expectedSha512 = resolveTask->assetSnapshot.pathInfo.sha512;
            resolveTask->projectDir = candidateDir;
            const auto automationTask = runtime->automationTasks().createTask(
                Automation::OperationIds::audio_clips::apply_resolved_path,
                resolveTask->documentVersion,
                Automation::ObjectRef{Automation::ObjectKind::Clip, resolveTask->clipId},
                DocumentTaskCompletion::cancellation(resolveTask));
            resolveTask->automationTaskId = automationTask.taskId;
            runtime->automationTasks().markRunning(automationTask.taskId);

            m_resolveTasks.append(resolveTask);
            beginResolve(audioClip->id(), resolveTask);
            DocumentTaskCompletion::start(resolveTask, this, [this, interactive](auto *done) {
                handleResolveTaskFinished(done, interactive);
            });
        }
    }
}

void AudioDecodingController::handleTaskFinished(DecodeAudioTask *task, const bool interactive) {
    m_tasks.removeOne(task);
    auto *runtime = automationRuntime();
    if (!runtime)
        return;

    const AudioTaskResult job(*task);
    runtime->whenDocumentIdle(
        job.version.documentId, this,
        [this, runtime, job, interactive, success = task->success, error = task->errorMessage,
         audio = task->result()] {
            const auto finish = qScopeGuard([&] { endDecode(job.clipId, job.id); });
            const auto operation = Automation::OperationIds::audio_clips::apply_decode_cache;
            if (!job.available(*runtime, operation))
                return;
            if (m_inFlightByClip.value(job.clipId).decode != job.id) {
                runtime->automationTasks().cancel(job.id);
                return;
            }
            const auto clip = Automation::ClipId(job.clipId);
            if (success) {
                job.commit(*runtime, [&](const auto &command) {
                    return runtime->project().applyAudioDecodeCache(command, clip, job.asset,
                                                                    audio);
                });
            } else if (!QFileInfo(job.asset.path).isFile()) {
                job.commit(
                    *runtime,
                    [&](const auto &command) {
                        return runtime->project().setAudioClipPathStatus(
                            command, clip, job.asset, AudioClip::PathStatus::Missing);
                    },
                    Automation::AutomationError{.code =
                                                    Automation::AutomationErrorCode::FileNotFound,
                                                .message = QStringLiteral("Audio file is missing"),
                                                .operationId = operation});
            } else {
                runtime->automationTasks().fail(job.id,
                                                {.code = Automation::AutomationErrorCode::IoError,
                                                 .message = error,
                                                 .operationId = operation});
                if (interactive && m_notifier)
                    m_notifier(tr("Failed to open audio file: %1").arg(job.asset.path));
            }
        });
}

void AudioDecodingController::terminateTaskByClipId(const int clipId) {
    // A prepared result can still be waiting for a modal operation after its worker exited.
    if (auto *runtime = automationRuntime()) {
        const auto current = m_inFlightByClip.value(clipId);
        for (const auto &id : {current.decode, current.resolve}) {
            if (!id.isNull())
                runtime->automationTasks().requestCancel(runtime->documentVersion().documentId, id);
        }
    }
    for (const auto task : m_tasks)
        if (task->clipId == clipId)
            taskManager->terminateTask(task);
    for (const auto task : m_resolveTasks)
        if (task->clipId == clipId)
            taskManager->terminateTask(task);
}
