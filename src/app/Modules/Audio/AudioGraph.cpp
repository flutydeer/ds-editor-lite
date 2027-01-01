#include "AudioGraph.h"

#include "AudioExporter.h"
#include "dspx/DspxInferencePieceContext.h"
#include "dspx/DspxSingingClipInferenceContext.h"
#include "dspx/DspxTrackInferenceContext.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>

#include <TalcsCore/Decibels.h>
#include <TalcsCore/PositionableMixerAudioSource.h>
#include <TalcsDspx/DspxAudioClipContext.h>
#include <TalcsDspx/DspxTrackContext.h>
#include <TalcsFormat/FormatManager.h>
#include <TalcsWidgets/StandardFormatEntry.h>
#include <TalcsWidgets/WavpackFormatEntry.h>

#include <QDataStream>
#include <QFileInfo>
#include <QSet>
#include <cmath>
#include <utility>

namespace Audio::Graph {
    qint64 samplePosition(const Timeline &timeline, const double tick, const double sampleRate) {
        // Quantize absolute boundaries once. Timeline also normalizes repeated tempo points.
        return qRound64(timeline.tickToSec(tick) * sampleRate);
    }

    void initializeFormats(talcs::DspxProjectContext &project) {
        auto *manager = new talcs::FormatManager(&project);
        manager->addEntry(new talcs::StandardFormatEntry);
        manager->addEntry(new talcs::WavpackFormatEntry);
        project.setFormatManager(manager);
    }

    void setControl(talcs::PositionableMixerAudioSource *mixer, const TrackControl &control) {
        mixer->setGain(talcs::Decibels::decibelsToGain(control.gain()));
        mixer->setPan(static_cast<float>(control.pan()));
        mixer->setSilentFlags(control.mute() ? -1 : 0);
    }

    void setTrackControl(talcs::DspxTrackContext *track, const TrackControl &control) {
        setControl(track->controlMixer(), control);
        track->projectContext()->masterTrackMixer()->setSourceSolo(track->controlMixer(),
                                                                   control.solo());
    }

    void positionAudioClip(talcs::DspxAudioClipContext *target, const AudioClip &clip,
                           const Timeline &timeline) {
        // TALCS converts clipStart, start + clipStart and start + clipStart + clipLen.
        // For an audio file the first term must encode the real-time trim from time zero.
        // The material origin may thus be negative. Singing clips instead use local samples.
        const int visibleStart = clip.start() + clip.clipStart();
        if (!clip.hasRealTimeAnchor()) {
            target->setStart(clip.start());
            target->setClipStart(clip.clipStart());
            target->setClipLen(clip.clipLen());
        } else {
            const int trim = qMax(0, qRound(timeline.msToTick(clip.trimStartMs())));
            const double visibleMs = timeline.tickToMs(visibleStart);
            const int end = qRound(timeline.msToTick(visibleMs + clip.playLengthMs()));
            target->setStart(visibleStart - trim);
            target->setClipStart(trim);
            target->setClipLen(qMax(1, end - visibleStart));
        }
        // The setters skip equal ticks, even when the tempo map has changed.
        target->updatePosition();
    }

    bool loadAudioClip(talcs::DspxAudioClipContext *target, const AudioClip &clip) {
        const QFileInfo file(clip.path());
        if (!file.isAbsolute() || !file.isFile())
            return false;
        const auto workspace = clip.workspace().value("diffscope.audio.formatData");
        QVariant userData;
        QDataStream stream(
            QByteArray::fromBase64(workspace.value("userData").toString().toLatin1()));
        stream >> userData;
        const auto entryClass = workspace.value("entryClassName").toString();
        auto *manager = target->trackContext()->projectContext()->formatManager();
        auto *io = manager->getFormatLoad(clip.path(), userData, entryClass);
        if (!io)
            return false;
        target->loadAudio(io);
        return true;
    }

    void setSingingClip(talcs::DspxSingingClipInferenceContext *target, const SingingClip &clip) {
        target->setStart(clip.start());
        target->setClipStart(clip.clipStart());
        target->setClipLen(clip.clipLen());
        target->controlMixer()->setGain(talcs::Decibels::decibelsToGain(clip.gain()));
        target->controlMixer()->setSilentFlags(clip.mute() ? -1 : 0);
    }

    void positionPiece(talcs::DspxInferencePieceContext *target, const InferPiece &piece,
                       const Timeline &timeline) {
        const auto start = piece.localStartTick(timeline);
        const auto end = piece.localEndTick(timeline);
        target->setPos(start);
        target->setLength(end - start);
    }

    std::optional<QList<InferPiece *>>
        audiblePieces(const SingingClip &clip, const Timeline &timeline, const double sampleRate) {
        if (clip.pieces().isEmpty() || !clip.skippedPhraseRanges().isEmpty())
            return std::nullopt;
        const bool trimmed = clip.clipStart() != 0 || clip.clipLen() < clip.length();
        const auto visibleStart =
            samplePosition(timeline, clip.start() + clip.clipStart(), sampleRate);
        const auto visibleEnd = samplePosition(timeline, clip.endTick(), sampleRate);
        if (visibleEnd <= visibleStart)
            return std::nullopt;
        auto next = clip.notes().cbegin();
        QList<InferPiece *> selected;
        for (auto *piece : clip.pieces()) {
            // A new note may not belong to any old piece. Check the whole partition
            // before trusting even an apparently hidden piece's boundaries.
            if (piece->dirty || piece->clip != &clip || piece->notes.isEmpty())
                return std::nullopt;
            for (auto *note : std::as_const(piece->notes)) {
                if (next == clip.notes().cend() || *next != note)
                    return std::nullopt;
                ++next;
            }
            if (!trimmed)
                continue;
            const auto head = piece->phonemeHeadLayout();
            if (!head.hasValidBounds() || !std::isfinite(piece->paddingEndMs) ||
                piece->paddingEndMs < 0)
                return std::nullopt;
            auto first = clip.start() + piece->localStartTick(timeline);
            if (piece->acousticInferStatus != Success) {
                // Duration inference can move the leading phonemes earlier.
                first = qMin(first, head.earliestAllowedStartTick(
                                        timeline, piece->notes.constFirst()->globalStart()));
            }
            const auto last = clip.start() + piece->localEndTick(timeline);
            const auto start = samplePosition(timeline, first, sampleRate);
            const auto end = samplePosition(timeline, last, sampleRate);
            if (end <= start)
                return std::nullopt;
            if (start < visibleEnd && visibleStart < end)
                selected.append(piece);
        }
        if (next != clip.notes().cend())
            return std::nullopt;
        return trimmed ? selected : clip.pieces();
    }

    bool OfflineProject::load(const AppModel &model, const QList<Track *> &audibleTracks,
                              const QSet<int> &pieceIds, const double sampleRate, QString &error) {
        m_lengthTicks = model.projectLengthInTicks();
        setTimeConverter([timeline = model.timeline(), sampleRate](int tick) {
            return samplePosition(timeline, tick, sampleRate);
        });
        initializeFormats(*this);
        setBufferingReadAheadSize(0);
        setControl(masterControlMixer(), model.masterControl());
        const QSet<Track *> audible(audibleTracks.cbegin(), audibleTracks.cend());
        const auto &tracks = model.tracks();
        for (int i = 0; i < tracks.size(); ++i) {
            // Preserve source indices and the project's solo layout. Only audible inputs
            // need streams, so a missing file on another track cannot block the export.
            auto *track = tracks.at(i);
            auto *target = addTrack(i);
            target->setData(track->name());
            setTrackControl(target, track->control());
            if (!audible.contains(track))
                continue;
            talcs::DspxTrackInferenceContext *singing = nullptr;
            for (const auto *clip : track->clips()) {
                if (clip->mute())
                    continue;
                if (const auto *audio = qobject_cast<const AudioClip *>(clip)) {
                    auto *output = target->addAudioClip(audio->id());
                    positionAudioClip(output, *audio, model.timeline());
                    output->controlMixer()->setGain(talcs::Decibels::decibelsToGain(audio->gain()));
                    if (!loadAudioClip(output, *audio)) {
                        error = Audio::AudioExporter::tr(
                                    "Cannot load audio for clip \"%1\". Relink the "
                                    "file or mute the clip.")
                                    .arg(audio->name());
                        return false;
                    }
                } else if (const auto *voice = qobject_cast<const SingingClip *>(clip)) {
                    if (voice->notes().count() == 0)
                        continue;
                    if (!singing) {
                        singing = new talcs::DspxTrackInferenceContext(target);
                        singing->setMode(talcs::DspxTrackInferenceContext::Export);
                    }
                    auto *output = singing->addSingingClip(voice->id());
                    setSingingClip(output, *voice);
                    for (const auto *piece : voice->pieces()) {
                        if (!pieceIds.contains(piece->id()))
                            continue;
                        auto *source = output->addInferencePiece(piece->id());
                        positionPiece(source, *piece, model.timeline());
                        if (!source->determine(piece->audioPath)) {
                            error = Audio::AudioExporter::tr(
                                        "Cannot load the rendered audio for clip \"%1\".")
                                        .arg(voice->name());
                            return false;
                        }
                    }
                }
            }
        }
        return true;
    }
}
