#pragma once

#include <TalcsDspx/DspxProjectContext.h>
#include <QSet>
#include <optional>

class AppModel;
class AudioClip;
class InferPiece;
class SingingClip;
class Timeline;
class Track;
class TrackControl;

namespace talcs {
    class DspxAudioClipContext;
    class DspxInferencePieceContext;
    class DspxSingingClipInferenceContext;
}

namespace Audio::Graph {
    [[nodiscard]] qint64 samplePosition(const Timeline &timeline, double tick, double sampleRate);
    void initializeFormats(talcs::DspxProjectContext &project);
    void setControl(talcs::PositionableMixerAudioSource *mixer, const TrackControl &control);
    void setTrackControl(talcs::DspxTrackContext *track, const TrackControl &control);
    void positionAudioClip(talcs::DspxAudioClipContext *target, const AudioClip &clip,
                           const Timeline &timeline);
    [[nodiscard]] bool loadAudioClip(talcs::DspxAudioClipContext *target, const AudioClip &clip);
    void setSingingClip(talcs::DspxSingingClipInferenceContext *target, const SingingClip &clip);
    void positionPiece(talcs::DspxInferencePieceContext *target, const InferPiece &piece,
                       const Timeline &timeline);
    // An empty selection is valid silence. A missing selection means the current
    // segmentation cannot reliably locate all of the clip's notes.
    [[nodiscard]] std::optional<QList<InferPiece *>>
        audiblePieces(const SingingClip &clip, const Timeline &timeline, double sampleRate);

    // Owns the mixers and open input streams. Rendering never follows edits or device changes.
    class OfflineProject final : public talcs::DspxProjectContext {
    public:
        [[nodiscard]] bool load(const AppModel &model, const QList<Track *> &audibleTracks,
                                const QSet<int> &pieceIds, double sampleRate, QString &error);

        [[nodiscard]] int lengthTicks() const {
            return m_lengthTicks;
        }

    private:
        int m_lengthTicks = 0;
    };
}
