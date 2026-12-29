#include "TrackController.h"
#include <TalcsFormat/AbstractAudioFormatIO.h>

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/OperationIds.h"
#include "Automation/ProjectAutomationDtos.h"
#include "EditorViewController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/Tasks/AudioTaskResult.h"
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
#include <lite/Support/FileTarget.h>

#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMimeData>
#include <QWindow>

#include <algorithm>
#include <cmath>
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

struct TrackController::AudioImport {
    Automation::DocumentId document;
    int trackId;
    int tick;
    FileSystem::FileTarget source;
    PreparedAudioItem prepared;
};

void TrackController::onAddAudioClip(const QString &path, talcs::AbstractAudioFormatIO *io,
                                     const QJsonObject &workspace, const int id, const int tick) {
    // The decode task takes ownership of `io` (the dialog already probed the
    // format); both dialog and drag-drop paths go through the same preparer.
    auto *decodeTask = AudioFilePreparer::createPrepareTask(path, io, workspace);
    auto *runtime = automationRuntime();
    if (!runtime || runtime->shutdownCommitted()) {
        delete decodeTask;
        return;
    }
    decodeTask->documentVersion = runtime->documentVersion();
    decodeTask->trackId = id;
    decodeTask->tick = tick;
    TaskDialog::showForTask(*decodeTask, m_presentationWindow.data());
    DocumentTaskCompletion::start(
        decodeTask, this, [this, source = FileSystem::FileTarget::resolve(path)](auto *done) {
            auto *runtime = automationRuntime();
            if (!runtime || done->terminated())
                return;
            const auto document = done->documentVersion.documentId;
            if (!done->success || !done->exceptionMessage().isEmpty()) {
                runtime->whenDocumentIdle(document, this, [this, path = done->path] {
                    MessageDialog::showNotice(tr("Error"), tr("Failed to open audio file:"), path,
                                              tr("Close"), m_presentationWindow.data());
                });
                return;
            }
            const AudioImport item{document, done->trackId, done->tick, source,
                                   AudioFilePreparer::prepareResult(done)};
            runtime->whenDocumentIdle(document, this, [this, item] { insertPreparedAudio(item); });
        });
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

void TrackController::insertPreparedAudio(const AudioImport &item, const bool newTrack) {
    auto *runtime = automationRuntime();
    if (!runtime || runtime->shutdownCommitted() ||
        runtime->documentVersion().documentId != item.document)
        return;

    const auto &audio = item.prepared;
    const QFileInfo file(audio.path);
    const auto report = [this, &audio](const QString &error) {
        MessageDialog::showNotice(tr("Error"), error, audio.path, tr("Close"),
                                  m_presentationWindow.data());
    };
    if (!item.source.exists() || FileSystem::FileTarget::resolve(audio.path) != item.source) {
        report(tr("The audio file changed during import. Please select it again."));
        return;
    }
    if (!newTrack && !appModel->findTrackById(item.trackId)) {
        auto *dialog = new MessageDialog(
            tr("Import Audio"),
            tr("The target track was removed. Import %1 to a new track?").arg(file.fileName()),
            m_presentationWindow.data());
        dialog->setProjectModal();
        dialog->addButton(MessageDialog::standardButtonText("Cancel"), DialogCommand::Cancel,
                          DialogCommand::RejectRole);
        dialog->addAccentButton(tr("Import to New Track"), DialogCommand::Ok,
                                DialogCommand::AcceptRole);
        connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
        connect(dialog, &MessageDialog::buttonChosen, this,
                [this, runtime = QPointer(runtime), item](int choice) {
                    if (runtime && choice == DialogCommand::Ok) {
                        runtime->whenDocumentIdle(
                            item.document, this, [this, item] { insertPreparedAudio(item, true); });
                    }
                });
        dialog->show();
        return;
    }

    // Rebase the absolute insertion tick on the current tempo map and project location.
    const auto &timeline = appModel->timeline();
    const auto endTick = timeline.msToTick(timeline.tickToMs(item.tick) + audio.durationMs);
    if (item.tick < 0 || !std::isfinite(endTick) || endTick < item.tick ||
        endTick > std::numeric_limits<int>::max() || item.tick == std::numeric_limits<int>::max()) {
        report(tr("The audio clip is outside the supported timeline."));
        return;
    }
    const auto length = qMax(1, qRound(endTick) - item.tick);
    Automation::ClipDraftDto draft;
    draft.clientRef = QStringLiteral("audio");
    draft.type = Automation::ClipDraftDto::Type::Audio;
    draft.properties.name = file.baseName();
    draft.properties.start = item.tick;
    draft.properties.length = length;
    draft.properties.clipLen = length;
    draft.properties.trimStartMs = 0;
    draft.properties.playLengthMs = audio.durationMs;
    draft.properties.materialLengthMs = audio.durationMs;
    draft.audioPath = audio.path;
    draft.audioInfo = audio.audioInfo;
    draft.audioPathInfo = {
        DiffscopeAudioWorkspace::relativeDirFor(audio.path, runtime->documentPath()), {}};
    draft.hasRealTimeAnchor = true;
    draft.workspace.insert("diffscope.audio.formatData", audio.workspace);
    const auto context = commandContext(*runtime);
    const auto commit = [&] {
        if (!newTrack)
            return runtime->project().insertClips(context,
                                                  {
                                                      {Automation::TrackId(item.trackId), draft}
            });
        Automation::TrackDraftDto track;
        track.name = draft.properties.name;
        track.clips = {draft};
        return runtime->project().insertTrack(context, appModel->tracks().size(), track);
    }();
    if (!commit) {
        report(commit.getError().message);
        return;
    }
    for (const auto &created : commit.get().createdObjects) {
        if (created.clientRef == draft.clientRef) {
            auto *clip = appModel->findClipById(created.object.value);
            scheduleHashUpdate(qobject_cast<AudioClip *>(clip));
        }
    }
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
        DocumentTaskCompletion::cancellation(hashTask));
    hashTask->automationTaskId = automationTask.taskId;
    runtime->automationTasks().markRunning(automationTask.taskId);
    DocumentTaskCompletion::start(hashTask, trackController, [](auto *done) {
        auto *runtime = automationRuntime();
        if (!runtime)
            return;
        const AudioTaskResult job(*done);
        runtime->whenDocumentIdle(
            job.version.documentId, trackController,
            [runtime, job, success = done->success, hash = done->resultSha512] {
                const auto operation = Automation::OperationIds::audio_clips::set_hash;
                if (!job.available(*runtime, operation))
                    return;
                if (!success || hash.isEmpty()) {
                    runtime->automationTasks().fail(
                        job.id, {.code = Automation::AutomationErrorCode::IoError,
                                 .message = QStringLiteral("Failed to compute audio hash"),
                                 .operationId = operation});
                    return;
                }
                job.commit(*runtime, [&](const auto &command) {
                    return runtime->project().setAudioClipHash(
                        command, Automation::ClipId(job.clipId), job.asset, hash);
                });
            });
    });
}
