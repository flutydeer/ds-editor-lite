#include "TrackEditorContextMenuController.h"

#include "TrackEditorView.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/AudioDecodingController.h"
#include "Controller/TrackController.h"
#include "Controller/PlaybackController.h"
#include "Global/ControllerGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/ClipboardDataModel/DecodedClipboardPayload.h"
#include "Modules/Audio/AudioContext.h"
#include "Modules/Extractors/MidiExtractController.h"
#include "UI/Dialogs/Clip/ClipPropertiesDialog.h"
#include "UI/Utils/QuickMenu.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "UI/Views/Common/EditorMenuPreviewGuard.h"

#include <lite/GUI/Utils/IconUtils.h>
#include <lite/MusicBase/TimelineSnapUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include "UI/Utils/AudioFilePicker.h"
#include <TalcsFormat/AbstractAudioFormatIO.h>

#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QHash>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMimeData>
#include <QWindow>

#include <memory>
#include <optional>

namespace {

    std::shared_ptr<DecodedClipsPayload> decodeClipboardClips() {
        const auto *mimeData = QGuiApplication::clipboard()->mimeData();
        const auto format = ControllerGlobal::ElemMimeType.at(ControllerGlobal::Clip);
        if (!mimeData || !mimeData->hasFormat(format))
            return {};

        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(mimeData->data(format), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject())
            return {};

        auto payload = std::make_shared<DecodedClipsPayload>(document.object());
        if (payload->isEmpty())
            return {};
        return payload;
    }

    using AudioSources = QHash<QString, const AudioClip *>;

    AudioSources loadedAudioSources() {
        AudioSources sources;
        for (const auto *track : appModel->tracks()) {
            for (const auto *clip : track->clips()) {
                const auto *audio = qobject_cast<const AudioClip *>(clip);
                if (audio && !audio->path().isEmpty() && audio->audioInfo().frames > 0 &&
                    audioDecodingController->loadState(audio) ==
                        AppGlobal::AudioClipLoadState::Loaded)
                    sources.insert(audio->path(), audio);
            }
        }
        return sources;
    }

    TrackPastePreviewData makePreviewData(const ClipsInfo &info) {
        TrackPastePreviewData data;
        std::optional<AudioSources> sources;
        data.clips.reserve(info.clips.size());
        for (int index = 0; index < info.clips.size(); ++index) {
            const auto *clip = info.clips.at(index);
            if (!clip)
                continue;

            TrackPastePreviewClip preview;
            preview.type = clip->clipType();
            preview.properties = Clip::ClipCommonProperties(*clip);
            preview.trackIndexOffset = info.trackIndexOffsets.value(index, 0);
            if (const auto *singing = qobject_cast<const SingingClip *>(clip)) {
                preview.notes.reserve(singing->notes().count());
                for (const auto *note : singing->notes()) {
                    preview.notes.append(TrackPastePreviewNote{note->localStart(), note->length(),
                                                               note->keyIndex()});
                }
            } else if (const auto *audio = qobject_cast<const AudioClip *>(clip)) {
                // The clipboard omits peak caches. Reuse a matching project source so hover
                // never starts a decode or follows an unknown path from the clipboard.
                if (!sources)
                    sources = loadedAudioSources();
                const auto *source = sources->value(audio->path());
                if (source && source->referenceDirectory() == audio->referenceDirectory() &&
                    source->pathInfo().sha512 == audio->pathInfo().sha512) {
                    preview.audioPath = source->path();
                    preview.audioInfo = source->audioInfo();
                }
            }
            data.clips.append(std::move(preview));
        }
        return data;
    }

} // namespace

TrackEditorContextMenuController::TrackEditorContextMenuController(TrackEditorView *owner)
    : QObject(owner), m_owner(owner) {
}

void TrackEditorContextMenuController::showMenu(const TrackEditorMenuContext &context,
                                                QQuickItem *menuAnchor,
                                                ITrackEditorPreviewHost *previewHost) {
    if (!m_owner || !menuAnchor || context.trackIndex < 0 ||
        context.trackIndex >= appModel->tracks().size())
        return;

    auto actions = std::make_unique<QuickMenu>();
    auto &menu = *actions;
    const QPointer<QQuickItem> anchor(menuAnchor);
    QAction *previewAction = nullptr;
    if (context.target == TrackEditorMenuContext::Target::Background) {
        auto *create = menu.addAction(tr("New singing clip"));
        create->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/midi_clip_16_filled.svg")));
        connect(create, &QAction::triggered, this, [context] {
            trackController->onNewSingingClip(context.trackIndex, context.snappedTick);
        });

        auto *insertAudio = menu.addAction(tr("Insert audio clip..."));
        insertAudio->setIcon(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/audio_clip_16_filled.svg")));
        connect(insertAudio, &QAction::triggered, this,
                [this, context] { insertAudioClip(context.trackIndex, context.snappedTick); });
        menu.addSeparator();

        const auto payload = decodeClipboardClips();
        auto *paste = menu.addAction(tr("&Paste"));
        previewAction = paste;
        paste->setIcon(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/clipboard_paste_16_regular.svg")));
        paste->setEnabled(payload != nullptr);
        if (payload) {
            const auto previewData = makePreviewData(payload->info());
            // The preview and pasteClips() must use the same snapped tick.
            const auto previewTick = context.snappedTick;
            connect(paste, &QAction::hovered, this,
                    [anchor, previewHost, previewData, previewTick, context] {
                        if (anchor && previewHost) {
                            previewHost->showTrackPastePreview(previewData, previewTick,
                                                               context.trackIndex);
                        }
                    });
            connect(paste, &QAction::triggered, this, [payload, context] {
                trackController->pasteClips(payload->info(), context.snappedTick,
                                            context.trackIndex);
            });
        }
    } else {
        if (context.target == TrackEditorMenuContext::Target::AudioClip) {
            auto *relink = new QAction(tr("Relink Audio File..."), &menu);
            relink->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/link_16_filled.svg")));
            connect(relink, &QAction::triggered, this,
                    [this, clipId = context.clipId] { relocateAudioClip(clipId); });

            auto *extractMidi = new QAction(tr("Extract MIDI Score"), &menu);
            extractMidi->setIcon(
                IconUtils::menuIcon(QStringLiteral(":/svg/icons/arrow_export_16_regular.svg")));
            connect(extractMidi, &QAction::triggered, this, [clipId = context.clipId] {
                if (const auto *audio =
                        qobject_cast<const AudioClip *>(appModel->findClipById(clipId))) {
                    midiExtractController->runExtractMidi(audio);
                }
            });

            if (context.audioMissing) {
                menu.addAction(relink);
                menu.addSeparator();
                menu.addAction(extractMidi);
            } else {
                menu.addAction(extractMidi);
                menu.addAction(relink);
            }
            menu.addSeparator();
        }

        auto *cut = menu.addAction(tr("Cu&t"));
        cut->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/cut_16_regular.svg")));
        connect(cut, &QAction::triggered, this, &TrackEditorContextMenuController::cutSelection);

        auto *copy = menu.addAction(tr("&Copy"));
        copy->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/copy_16_regular.svg")));
        connect(copy, &QAction::triggered, this, &TrackEditorContextMenuController::copySelection);

        auto *remove = menu.addAction(tr("&Delete"));
        remove->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/delete_16_regular.svg")));
        const auto selectedIds = context.selectedClipIds.isEmpty() ? QList<int>{context.clipId}
                                                                   : context.selectedClipIds;
        connect(remove, &QAction::triggered, this,
                [this, selectedIds] { deleteSelection(selectedIds); });

        auto *splitClip = menu.addAction(tr("Split Clip"));
        splitClip->setIcon(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/arrow_split_16_filled.svg")));
        // Snap the raw right-click tick to the same WYSIWYG grid the split
        // command commits with, mirroring the note split's snap-nearest rule
        const auto *contextClip = appModel->findClipById(context.clipId);
        int splitTick = 0;
        bool splitValid = false;
        if (contextClip) {
            const auto visibleStart = contextClip->start() + contextClip->clipStart();
            const auto visibleEnd = visibleStart + contextClip->clipLen();
            splitTick = TimelineSnapUtils::snapNearest(context.rawTick,
                                                       gridStepAt(context.rawTick),
                                                       appModel->timeline());
            splitValid = splitTick > visibleStart && splitTick < visibleEnd;
        }
        splitClip->setEnabled(splitValid);
        previewAction = splitClip;
        if (splitValid) {
            connect(splitClip, &QAction::hovered, this,
                    [anchor, previewHost, trackIndex = context.trackIndex, splitTick] {
                        if (anchor && previewHost)
                            previewHost->showTrackSplitPreview({trackIndex, splitTick});
                    });
            connect(splitClip, &QAction::triggered, this,
                    [clipId = context.clipId, splitTick] {
                        trackController->onSplitClip(clipId, splitTick);
                    });
        }

        QList<int> clipIds;
        clipIds.reserve(selectedIds.size());
        bool hasMuted = false;
        bool hasUnmuted = false;
        for (const auto id : selectedIds) {
            const auto *clip = appModel->findClipById(id);
            if (!clip)
                continue;
            clipIds.append(id);
            if (clip->mute())
                hasMuted = true;
            else
                hasUnmuted = true;
        }

        menu.addSeparator();
        auto *mute = menu.addAction(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/speaker_mute_16_regular.svg")),
            tr("Mute"));
        mute->setEnabled(hasUnmuted);
        connect(mute, &QAction::triggered, this,
                [clipIds] { trackController->setClipsMute(clipIds, true); });
        auto *unmute = menu.addAction(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/speaker_2_16_regular.svg")),
            tr("Unmute"));
        unmute->setEnabled(hasMuted);
        connect(unmute, &QAction::triggered, this,
                [clipIds] { trackController->setClipsMute(clipIds, false); });
        menu.addSeparator();
        auto *properties = menu.addAction(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/info_16_regular.svg")),
            tr("Properties..."));
        properties->setEnabled(clipIds.size() == 1);
        connect(properties, &QAction::triggered, this, [this, clipIds, anchor] {
            if (clipIds.size() == 1)
                showClipProperties(clipIds.first(), anchor);
        });
    }

    new EditorMenuPreviewGuard(&menu, previewAction, [anchor, previewHost] {
        if (anchor && previewHost) {
            previewHost->clearTrackPastePreview();
            previewHost->clearTrackSplitPreview();
        }
    });
    EditorContextMenuPresenter::popup(std::move(actions), menuAnchor, context.globalPos);
}

void TrackEditorContextMenuController::cutSelection() const {
    trackController->cutSelectedClips();
}

void TrackEditorContextMenuController::copySelection() const {
    trackController->copySelectedClips();
}

void TrackEditorContextMenuController::pasteSelection() const {
    const auto payload = decodeClipboardClips();
    if (!payload)
        return;
    auto trackIndex = appStatus->selectedTrackIndex.get();
    if (trackIndex < 0)
        trackIndex = 0;
    if (trackIndex >= appModel->tracks().size())
        return;
    const auto tick = qRound(playbackController->position());
    const auto snappedTick =
        TimelineSnapUtils::snapNearest(tick, gridStepAt(tick), appModel->timeline());
    trackController->pasteClips(payload->info(), snappedTick, trackIndex);
}

void TrackEditorContextMenuController::deleteSelection(const QList<int> &clipIds) const {
    const auto ids = clipIds.isEmpty() ? appStatus->selectedClips.get() : clipIds;
    if (!ids.isEmpty())
        trackController->onRemoveClips(ids);
}

int TrackEditorContextMenuController::gridStepAt(int tick) const {
    return m_owner ? m_owner->currentGridStep(tick) : 1;
}

void TrackEditorContextMenuController::selectAll() const {
    QList<int> ids;
    for (const auto *track : appModel->tracks()) {
        for (const auto *clip : track->clips())
            ids.append(clip->id());
    }
    trackController->setSelectedClips(ids);
    if (!ids.isEmpty())
        trackController->setActiveClip(ids.first());
}

void TrackEditorContextMenuController::insertAudioClip(const int trackIndex, const int tick) const {
    QPointer<Track> target = appModel->tracks().value(trackIndex);
    if (!target)
        return;
    AudioFilePicker::open(AudioContext::instance()->formatManager(), quickItemWindow(m_owner->quickContent()),
        tr("Select an Audio File"), QStringLiteral("."), [target, tick](AudioFilePicker::Selection file) {
            if (target && appModel->findTrackById(target->id()) == target)
                trackController->onAddAudioClip(file.path, file.io.release(), file.workspace, target->id(), tick);
        });
}

void TrackEditorContextMenuController::relocateAudioClip(const int clipId) const {
    QPointer<AudioClip> target = qobject_cast<AudioClip *>(appModel->findClipById(clipId));
    if (!target)
        return;
    AudioFilePicker::open(AudioContext::instance()->formatManager(), quickItemWindow(m_owner->quickContent()),
        tr("Select an Audio File"), QStringLiteral("."), [target, clipId](AudioFilePicker::Selection file) {
            if (target && appModel->findClipById(clipId) == target)
                trackController->onRelocateAudioClip(clipId, file.path, file.io.release(), file.workspace);
        });
}

void TrackEditorContextMenuController::showClipProperties(const int clipId,
                                                          QQuickItem *anchor) const {
    const auto *clip = appModel->findClipById(clipId);
    if (!clip || !anchor)
        return;
    const QPointer<Automation::CoreRuntime> runtime(
        AppContext::instance<Automation::CoreRuntime>());
    if (!runtime)
        return;
    auto *dialog = new ClipPropertiesDialog(clip->name(), clip->gain(), clip->mute(),
                                            quickItemWindow(anchor));
    dialog->setProjectModal();
    const auto documentId = runtime->documentVersion().documentId;
    connect(anchor, &QObject::destroyed, dialog, &QObject::deleteLater);
    connect(anchor, &QQuickItem::windowChanged, dialog, &QuickFormDialog::reject);
    connect(dialog, &QuickFormDialog::finished, dialog, &QObject::deleteLater);
    connect(dialog, &QuickFormDialog::accepted, this, [runtime, documentId, clipId, dialog] {
        if (runtime && runtime->documentVersion().documentId == documentId)
            trackController->setClipGainAndMute(clipId, dialog->gain(), dialog->muted());
    });
    dialog->show();
    dialog->requestActivate();
}
