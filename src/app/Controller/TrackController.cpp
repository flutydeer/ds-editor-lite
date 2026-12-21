#include "TrackController.h"
#include <TalcsFormat/AbstractAudioFormatIO.h>

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/OperationIds.h"
#include "Automation/ProjectAutomationDtos.h"
#include "EditorViewController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/Tasks/DocumentTaskCompletion.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/AudioInfoModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include <lite/Tasking/TaskManager.h>
#include "Tasks/ComputeAudioHashTask.h"
#include "Tasks/DecodeAudioTask.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include "Global/AppGlobal.h"
#include "Global/ControllerGlobal.h"
#include "Modules/Import/AudioFilePreparer.h"
#include <lite/ProjectModel/Utils/DiffscopeAudioWorkspace.h>

#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMimeData>
#include <QWindow>

#include <algorithm>
#include <limits>

namespace {
    Automation::CoreRuntime *automationRuntime() {
        return AppContext::instance<Automation::CoreRuntime>();
    }

    Automation::CommandContext commandContext(const Automation::CoreRuntime &runtime) {
        return {.expected = runtime.documentVersion(),
                .source = Automation::InvocationSource::TrustedGui};
    }

    Automation::GuiDocumentCommandContext
        guiDocumentContext(const Automation::CoreRuntime &runtime) {
        Q_ASSERT(runtime.windowId());
        const auto version = runtime.documentVersion();
        return {.documentId = version.documentId,
                .expectedRevision = version.revision,
                .windowId = *runtime.windowId(),
                .source = Automation::InvocationSource::TrustedGui};
    }

    Automation::ClipPropertiesDto clipPropertiesDto(const Clip::ClipCommonProperties &properties) {
        return {
            .id = Automation::ClipId(properties.id),
            .name = properties.name,
            .start = properties.start,
            .length = properties.length,
            .clipStart = properties.clipStart,
            .clipLen = properties.clipLen,
            .gain = properties.gain,
            .mute = properties.mute,
            .trimStartMs = properties.trimStartMs,
            .playLengthMs = properties.playLengthMs,
            .materialLengthMs = properties.materialLengthMs,
        };
    }
}

TrackController::TrackController(QObject *parent) : QObject(parent) {
}

TrackController::~TrackController() = default;

LITE_SINGLETON_IMPLEMENT_INSTANCE(TrackController)

void TrackController::setPresentationWindow(QWindow *window) {
    m_presentationWindow = window;
}

void TrackController::onNewTrack() {
    onInsertNewTrack(appModel->tracks().count());
}

void TrackController::onInsertNewTrack(const qsizetype index) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    Automation::TrackDraftDto draft;
    draft.name = tr("New Track");
    runtime->project().insertTrack(commandContext(*runtime), index, draft);
}

void TrackController::onAppendTrack(Track *track) {
    if (!track)
        return;
    const auto draft = Automation::trackDraftDto(*track);
    delete track;
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    runtime->project().insertTrack(commandContext(*runtime), appModel->tracks().count(), draft);
}

void TrackController::onRemoveTrack(const int id) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    runtime->project().removeTracks(commandContext(*runtime), {Automation::TrackId(id)});
}

void TrackController::onMoveTrack(const qsizetype fromIndex, const qsizetype toIndex) {
    auto *runtime = automationRuntime();
    if (!runtime || fromIndex < 0 || fromIndex >= appModel->tracks().size())
        return;
    const auto trackId = Automation::TrackId(appModel->tracks().at(fromIndex)->id());
    runtime->project().moveTrack(commandContext(*runtime), trackId, toIndex);
}

void TrackController::addAudioClipToNewTrack(const QString &filePath) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    Automation::TrackDraftDto track;
    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Audio;
    clip.audioPath = filePath;
    track.clips.append(std::move(clip));
    runtime->project().insertTrack(commandContext(*runtime), appModel->tracks().size(), track);
}

void TrackController::setActiveClip(const int clipId) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const auto id = clipId >= 0 ? std::optional(Automation::ClipId(clipId)) : std::nullopt;
    runtime->facade().setActiveClip(guiDocumentContext(*runtime), id);
}

void TrackController::setSelectedTrackIndex(const int trackIndex) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    std::optional<Automation::TrackId> trackId;
    if (trackIndex >= 0 && trackIndex < appModel->tracks().size())
        trackId = Automation::TrackId(appModel->tracks().at(trackIndex)->id());
    else if (trackIndex >= 0)
        return;
    runtime->facade().setSelectedTrack(guiDocumentContext(*runtime), trackId);
}

void TrackController::setSelectedClips(const QList<int> &clipIds) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    QList<Automation::ClipId> ids;
    ids.reserve(clipIds.size());
    for (const auto id : clipIds)
        ids.append(Automation::ClipId(id));
    runtime->facade().setSelectedClips(guiDocumentContext(*runtime), ids);
}

void TrackController::selectClipsAndTrack(const QList<int> &clipIds, int preferredTrack) {
    setSelectedClips(clipIds);
    if (preferredTrack < 0 && !clipIds.isEmpty())
        appModel->findClipById(clipIds.constFirst(), preferredTrack);
    if (preferredTrack >= 0)
        setSelectedTrackIndex(preferredTrack);
}

void TrackController::changeTrackProperty(const Track::TrackProperties &args) {
    qDebug() << "TrackController::changeTrackProperty" << args.gain << args.pan;
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    runtime->project().setTrackProperties(
        commandContext(*runtime),
        {Automation::TrackId(args.id), args.name, args.gain, args.pan, args.mute, args.solo});
}

void TrackController::changeTrackColor(const int trackId, const int colorIndex) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    runtime->project().setTrackColor(commandContext(*runtime), Automation::TrackId(trackId),
                                     colorIndex);
}


void TrackController::onAddAudioClip(const QString &path, talcs::AbstractAudioFormatIO *io,
                                     const QJsonObject &workspace, const int id, const int tick) {
    // The decode task takes ownership of `io` (the dialog already probed the
    // format); both dialog and drag-drop paths go through the same preparer.
    auto *decodeTask = AudioFilePreparer::createPrepareTask(path, io, workspace);
    if (const auto *runtime = automationRuntime())
        decodeTask->documentVersion = runtime->documentVersion();
    decodeTask->trackId = id;
    decodeTask->tick = tick;
    TaskDialog::showForTask(*decodeTask, m_presentationWindow.data());
    connect(
        decodeTask, &Task::finished, this,
        [decodeTask, this] { handleDecodeAudioTaskFinished(decodeTask); }, Qt::QueuedConnection);
    taskManager->addTask(decodeTask);
    taskManager->startTask(decodeTask);
}

void TrackController::onRelocateAudioClip(const int clipId, const QString &path,
                                          talcs::AbstractAudioFormatIO *io,
                                          const QJsonObject &workspace) {
    delete io;
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const AudioPathInfo newInfo{
        DiffscopeAudioWorkspace::relativeDirFor(path, documentWorkflowController->projectPath()),
        {}};
    const auto result = runtime->project().relocateAudioClip(
        commandContext(*runtime), Automation::ClipId(clipId), path, newInfo, workspace);
    if (result) {
        const auto *clip = appModel->findClipById(clipId);
        if (clip && clip->clipType() == IClip::Audio)
            scheduleHashUpdate(static_cast<const AudioClip *>(clip));
    }
}

void TrackController::confirmAudioClipPath(const int clipId) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const auto result = runtime->project().confirmAudioClipPath(commandContext(*runtime),
                                                                Automation::ClipId(clipId));
    if (result) {
        const auto *clip = appModel->findClipById(clipId);
        if (clip && clip->clipType() == IClip::Audio)
            scheduleHashUpdate(static_cast<const AudioClip *>(clip));
    }
}

void TrackController::onClipPropertyChanged(const Clip::ClipCommonProperties &args) {
    onClipPropertyChanged(args, -1);
}

void TrackController::onClipPropertyChanged(const Clip::ClipCommonProperties &args,
                                            const int newTrackIndex) {
    qDebug() << "TrackController::onClipPropertyChanged";
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    std::optional<Automation::TrackId> targetTrackId;
    if (newTrackIndex >= 0 && newTrackIndex < appModel->tracks().size())
        targetTrackId = Automation::TrackId(appModel->tracks().at(newTrackIndex)->id());
    (void) runtime->project().setClipProperties(commandContext(*runtime), clipPropertiesDto(args),
                                                targetTrackId);
}

void TrackController::setClipsMute(const QList<int> &clipIds, const bool mute) {
    auto *runtime = automationRuntime();
    if (!runtime || clipIds.isEmpty())
        return;
    QList<Automation::ClipPropertiesDto> batch;
    batch.reserve(clipIds.size());
    for (const auto clipId : clipIds) {
        const auto *clip = appModel->findClipById(clipId);
        if (!clip)
            continue;
        auto properties = Automation::clipPropertiesDto(*clip);
        properties.mute = mute;
        batch.append(std::move(properties));
    }
    if (batch.isEmpty())
        return;
    (void) runtime->project().setClipsProperties(commandContext(*runtime), batch);
}

void TrackController::setClipGainAndMute(const int clipId, const double gain, const bool mute) {
    auto *runtime = automationRuntime();
    if (!runtime || !appModel->findClipById(clipId))
        return;
    (void) runtime->project().patchClipProperties(
        commandContext(*runtime),
        {.id = Automation::ClipId(clipId), .gain = gain, .mute = mute});
}

void TrackController::onRemoveClips(const QList<int> &clipsId) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    QList<Automation::ClipId> ids;
    ids.reserve(clipsId.size());
    for (const auto id : clipsId)
        ids.append(Automation::ClipId(id));
    const auto result = runtime->project().removeClips(commandContext(*runtime), ids);
    if (result && result.get().changed && clipsId.contains(appStatus->activeClipId.get()))
        setActiveClip(-1);
}

void TrackController::onMoveClips(const QList<ClipGeometryEdit> &edits) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const auto trackCount = static_cast<int>(appModel->tracks().size());
    QList<Automation::ClipMoveDto> moves;
    QList<Automation::ClipStartDto> intoNewTrack;
    Track *newTrackSource = nullptr;
    moves.reserve(edits.size());
    for (const auto &edit : edits) {
        // The gesture may outlive a clip (an import finishing, an undo from elsewhere), so every
        // entry is re-resolved instead of trusted.
        Track *clipTrack = nullptr;
        if (!appModel->findClipById(edit.clipId, clipTrack) || !clipTrack)
            continue;
        const auto trackIndex = edit.trackIndex >= 0
                                    ? edit.trackIndex
                                    : static_cast<int>(appModel->tracks().indexOf(clipTrack));
        if (trackIndex < 0 || trackIndex > trackCount)
            continue;
        if (trackIndex == trackCount) {
            // The virtual append row: the drop went past the last track, so the
            // command creates that track. One extra row is the whole budget.
            intoNewTrack.append({Automation::ClipId(edit.clipId),
                                 edit.properties.start + edit.properties.clipStart});
            if (!newTrackSource)
                newTrackSource = clipTrack;
            continue;
        }
        moves.append({Automation::ClipId(edit.clipId),
                      Automation::TrackId(appModel->tracks().at(trackIndex)->id()),
                      edit.properties.start + edit.properties.clipStart});
    }
    const auto context = commandContext(*runtime);
    if (intoNewTrack.isEmpty()) {
        if (moves.isEmpty())
            return;
        (void) runtime->project().moveClips(context, moves);
        return;
    }
    // The created track continues the voice configuration of the track the
    // clips are leaving, so their inference pipelines survive the move.
    // Everything that describes a fresh track (name, mix, colour) starts over.
    auto draft = Automation::trackDraftDto(*newTrackSource);
    draft.clips.clear();
    draft.name = tr("New Track");
    draft.colorIndex = 0;
    draft.resolveColorIndex = true;
    draft.gain = 0.0;
    draft.pan = 0.0;
    draft.mute = false;
    draft.solo = false;
    (void) runtime->project().moveClipsWithNewTrack(context, draft, intoNewTrack, moves);
}

void TrackController::onResizeClips(const QList<ClipGeometryEdit> &edits) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    QList<Automation::ClipPropertiesDto> batch;
    batch.reserve(edits.size());
    for (const auto &edit : edits) {
        if (!appModel->findClipById(edit.clipId))
            continue;
        auto properties = edit.properties;
        properties.id = edit.clipId;
        batch.append(clipPropertiesDto(properties));
    }
    if (batch.isEmpty())
        return;
    (void) runtime->project().setClipsProperties(commandContext(*runtime), batch);
}

QList<int> TrackController::onDuplicateClips(const QList<ClipGeometryEdit> &edits) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return {};
    const auto trackCount = static_cast<int>(appModel->tracks().size());
    QList<Automation::ClipDuplicateTargetDto> targets;
    targets.reserve(edits.size());
    for (const auto &edit : edits) {
        // The gesture may outlive a clip (an import finishing, an undo from elsewhere), so every
        // entry is re-resolved instead of trusted.
        if (!appModel->findClipById(edit.clipId))
            continue;
        // A copy has to land on a real track. An out-of-range row has no destination, and
        // duplicating onto the source track instead would put the copy under the original.
        if (edit.trackIndex < 0 || edit.trackIndex >= trackCount)
            continue;
        targets.append({Automation::ClipId(edit.clipId),
                        Automation::TrackId(appModel->tracks().at(edit.trackIndex)->id()),
                        clipPropertiesDto(edit.properties)});
    }
    if (targets.isEmpty())
        return {};
    const auto result = runtime->project().duplicateClipsAt(commandContext(*runtime), targets);
    if (!result || !result.get().changed)
        return {};
    // The command reports one affected object per target, in that order.
    QList<int> createdIds;
    createdIds.reserve(targets.size());
    const auto &created = result.get().affectedObjects;
    for (qsizetype index = 0; index < targets.size() && index < created.size(); ++index)
        createdIds.append(created.at(index).value);
    return createdIds;
}

void TrackController::nudgeSelectedClips(const int deltaTicks, const int deltaTracks) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const auto &tracks = appModel->tracks();
    if (tracks.isEmpty())
        return;

    struct Pending {
        int clipId;
        int trackIndex;
        int visibleStart;
    };

    QList<Pending> pending;
    int minimumVisibleStart = 0;
    int minimumTrackIndex = 0;
    int maximumTrackIndex = 0;
    for (const auto id : appStatus->selectedClips.get()) {
        Track *track = nullptr;
        const auto *clip = appModel->findClipById(id, track);
        if (!clip || !track)
            continue;
        const auto trackIndex = static_cast<int>(tracks.indexOf(track));
        if (trackIndex < 0)
            continue;
        const auto visibleStart = clip->start() + clip->clipStart();
        if (pending.isEmpty()) {
            minimumVisibleStart = visibleStart;
            minimumTrackIndex = trackIndex;
            maximumTrackIndex = trackIndex;
        } else {
            minimumVisibleStart = std::min(minimumVisibleStart, visibleStart);
            minimumTrackIndex = std::min(minimumTrackIndex, trackIndex);
            maximumTrackIndex = std::max(maximumTrackIndex, trackIndex);
        }
        pending.append({id, trackIndex, visibleStart});
    }
    if (pending.isEmpty())
        return;

    // The whole selection moves as one block: clamp once, then apply the same delta everywhere.
    const auto appliedTicks = std::max(deltaTicks, -minimumVisibleStart);
    const auto appliedTracks = std::clamp(deltaTracks, -minimumTrackIndex,
                                          static_cast<int>(tracks.size()) - 1 - maximumTrackIndex);
    if (appliedTicks == 0 && appliedTracks == 0)
        return;

    QList<Automation::ClipMoveDto> moves;
    moves.reserve(pending.size());
    for (const auto &item : pending) {
        const auto trackIndex = item.trackIndex + appliedTracks;
        if (trackIndex < 0 || trackIndex >= tracks.size())
            continue;
        moves.append({Automation::ClipId(item.clipId),
                      Automation::TrackId(tracks.at(trackIndex)->id()),
                      item.visibleStart + appliedTicks});
    }
    if (moves.isEmpty())
        return;
    (void) runtime->project().moveClips(commandContext(*runtime), moves);
}

SingingClip *TrackController::onNewSingingClip(const int trackIndex, const int tick) {
    auto *runtime = automationRuntime();
    if (!runtime || trackIndex < 0 || trackIndex >= appModel->tracks().size())
        return nullptr;
    constexpr int bars = 4;
    const auto &timeline = appModel->timeline();
    const int startBar = timeline.tickToTime(qMax(0, tick)).measure;
    const int length = timeline.barToTick(startBar + bars) - timeline.barToTick(startBar);
    const auto track = appModel->tracks().at(trackIndex);
    Automation::ClipDraftDto draft;
    draft.type = Automation::ClipDraftDto::Type::Singing;
    draft.properties.name = tr("New Singing Clip");
    draft.properties.start = tick;
    draft.properties.length = length;
    draft.properties.clipLen = length;
    const auto result = runtime->project().insertClips(
        commandContext(*runtime), {
                                      {Automation::TrackId(track->id()), std::move(draft)}
    });
    if (!result || !result.get().changed || result.get().affectedObjects.isEmpty())
        return nullptr;
    const auto clipId = result.get().affectedObjects.first().value;
    setActiveClip(clipId);
    return static_cast<SingingClip *>(appModel->findClipById(clipId));
}

void TrackController::copySelectedClips() {
    const auto clipIds = appStatus->selectedClips.get();
    if (clipIds.isEmpty())
        return;

    QList<Clip *> clips;
    QList<int> trackIndexOffsets;
    int baseTrackIndex = -1;
    for (const auto id : clipIds) {
        Track *track;
        const auto clip = appModel->findClipById(id, track);
        if (!clip)
            continue;
        const auto trackIndex = appModel->tracks().indexOf(track);
        if (baseTrackIndex < 0)
            baseTrackIndex = trackIndex;
        clips.append(clip);
        trackIndexOffsets.append(trackIndex - baseTrackIndex);
    }

    if (clips.isEmpty())
        return;

    ClipsInfo info;
    if (auto *runtime = automationRuntime())
        info.sourceDocument = runtime->documentVersion().documentId;
    info.clips = clips;
    info.trackIndexOffsets = trackIndexOffsets;

    const auto json = ClipsInfo::serializeToJson(info);
    const auto array = QJsonDocument(json).toJson(QJsonDocument::Compact);
    const auto data = new QMimeData;
    data->setData(ControllerGlobal::ElemMimeType.at(ControllerGlobal::Clip), array);
    QGuiApplication::clipboard()->setMimeData(data);
}

void TrackController::cutSelectedClips() {
    copySelectedClips();
    onRemoveClips(appStatus->selectedClips.get());
}

void TrackController::pasteClips(const ClipsInfo &info, int tick, int trackIndex) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;

    const auto inserts = info.preparePaste(appModel->tracks(), tick, trackIndex,
                                           runtime->documentVersion().documentId);
    if (inserts.isEmpty())
        return;
    runtime->project().insertClips(commandContext(*runtime), inserts);
}

void TrackController::onSplitClip(const int clipId, const int tick) {
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    runtime->project().splitClip(commandContext(*runtime), Automation::ClipId(clipId), tick);
}

void TrackController::handleDecodeAudioTaskFinished(DecodeAudioTask *task) {
    if (DocumentTaskCompletion::deferCompletionWhileDocumentBusy(
            automationRuntime(), documentWorkflowController, task, this,
            [this](DecodeAudioTask *deferredTask) { handleDecodeAudioTaskFinished(deferredTask); }))
        return;

    const auto terminate = task->terminated();
    taskManager->removeTask(task);
    if (terminate) {
        delete task;
        return;
    }
    if (!task->success) {
        MessageDialog::showNotice(tr("Error"), tr("Failed to open audio file:"), task->path,
                                  tr("Close"), m_presentationWindow.data());
        delete task;
        return;
    }

    const auto tick = task->tick;
    const auto path = task->path;
    const auto trackId = task->trackId;
    const auto result = task->result();

    const auto sampleRate = result.sampleRate;
    const auto frames = result.frames;
    // Realtime truth comes from the file duration; ticks are derived at the
    // drop position under the current tempo map
    const auto &timeline = appModel->timeline();
    const double durationMs =
        sampleRate > 0 ? static_cast<double>(frames) * 1000.0 / sampleRate : 0.0;
    const double posMs = timeline.tickToMs(tick);
    const int length = qMax(1, qRound(timeline.msToTick(posMs + durationMs)) - tick);

    Automation::ClipDraftDto draft;
    draft.type = Automation::ClipDraftDto::Type::Audio;
    draft.properties.name = QFileInfo(path).baseName();
    draft.properties.start = tick;
    draft.properties.length = length;
    draft.properties.clipLen = length;
    draft.properties.trimStartMs = 0;
    draft.properties.playLengthMs = durationMs;
    draft.properties.materialLengthMs = durationMs;
    draft.audioPath = path;
    draft.audioInfo = result;
    draft.audioPathInfo = {
        DiffscopeAudioWorkspace::relativeDirFor(path, documentWorkflowController->projectPath()),
        {}};
    draft.hasRealTimeAnchor = true;
    draft.workspace.insert("diffscope.audio.formatData", task->workspace);
    auto *runtime = automationRuntime();
    if (runtime) {
        Automation::CommandContext context{.expected = task->documentVersion,
                                           .source = Automation::InvocationSource::TrustedGui};
        const auto commit = runtime->project().insertClips(
            context, {
                         {Automation::TrackId(trackId), std::move(draft)}
        });
        if (commit && commit.get().changed && !commit.get().affectedObjects.isEmpty()) {
            const auto clipId = commit.get().affectedObjects.first().value;
            const auto *clip = appModel->findClipById(clipId);
            if (clip && clip->clipType() == IClip::Audio)
                scheduleHashUpdate(static_cast<const AudioClip *>(clip));
        }
    }
    delete task;
}

void TrackController::scheduleHashUpdate(const AudioClip *clip) {
    if (!clip || clip->path().isEmpty())
        return;
    auto *runtime = automationRuntime();
    if (!runtime)
        return;
    const auto hashTask = new ComputeAudioHashTask;
    hashTask->clipId = clip->id();
    hashTask->documentVersion = runtime->documentVersion();
    hashTask->assetSnapshot = Automation::audioAssetSnapshotDto(*clip);
    hashTask->path = hashTask->assetSnapshot.path;
    const auto automationTask = runtime->automationTasks().createTask(
        Automation::OperationIds::audio_clips::set_hash, hashTask->documentVersion,
        Automation::ObjectRef{Automation::ObjectKind::Clip, hashTask->clipId},
        [hashTask] { hashTask->terminate(); });
    hashTask->automationTaskId = automationTask.taskId;
    runtime->automationTasks().markRunning(automationTask.taskId);
    connect(
        hashTask, &Task::finished, trackController,
        [hashTask] { trackController->handleComputeAudioHashTaskFinished(hashTask); },
        Qt::QueuedConnection);
    taskManager->addTask(hashTask);
    taskManager->startTask(hashTask);
}

void TrackController::handleComputeAudioHashTaskFinished(ComputeAudioHashTask *task) {
    if (DocumentTaskCompletion::deferCompletionWhileDocumentBusy(
            automationRuntime(), documentWorkflowController, task, this,
            [this](ComputeAudioHashTask *deferredTask) {
                handleComputeAudioHashTaskFinished(deferredTask);
            }))
        return;

    taskManager->removeTask(task);
    auto *runtime = automationRuntime();
    if (!runtime) {
        delete task;
        return;
    }
    if (!task->success || task->terminated()) {
        if (task->terminated())
            runtime->automationTasks().cancel(task->automationTaskId);
        else
            runtime->automationTasks().fail(
                task->automationTaskId,
                Automation::AutomationError{
                    .code = Automation::AutomationErrorCode::IoError,
                    .message = QStringLiteral("Failed to compute audio hash"),
                    .operationId = Automation::OperationIds::audio_clips::set_hash,
                });
        delete task;
        return;
    }
    auto contextResult = runtime->derivedWritebackContext(task->documentVersion, true);
    if (!contextResult) {
        runtime->automationTasks().fail(task->automationTaskId, contextResult.getError());
        delete task;
        return;
    }
    auto context = contextResult.get();
    const auto validation = runtime->project().setAudioClipHash(
        context, Automation::ClipId(task->clipId), task->assetSnapshot, task->resultSha512);
    if (!validation) {
        runtime->automationTasks().fail(task->automationTaskId, validation.getError());
        delete task;
        return;
    }
    const auto committing = runtime->automationTasks().beginCommitting(task->automationTaskId);
    if (!committing || !committing.get()) {
        if (committing)
            runtime->automationTasks().cancel(task->automationTaskId);
        delete task;
        return;
    }
    context.validateOnly = false;
    const auto result = runtime->project().setAudioClipHash(
        context, Automation::ClipId(task->clipId), task->assetSnapshot, task->resultSha512);
    if (result)
        runtime->automationTasks().succeed(task->automationTaskId, result.get());
    else
        runtime->automationTasks().fail(task->automationTaskId, result.getError());
    delete task;
}
