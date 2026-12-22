#pragma once

#include "TrackCanvasItem.h"
#include "TrackClipRenderer.h"
#include "UI/Views/Common/EditorPointerUtils.h"

#include <QHash>
#include <memory>

class TrackClipGesture;

// Hit testing reads current model and drag geometry before the next polish.
// Only frame preparation samples audio or lays out clip titles.
class TrackClipLayer {
public:
    TrackClipLayer(const EditorViewportController &viewport, const TrackClipGesture &gesture)
        : m_viewport(viewport), m_gesture(gesture) {
    }

    using ClipPresentation = TrackCanvasItem::ClipPresentation;
    using ClipSnapshot = TrackClipSnapshot;

    [[nodiscard]] static QRectF modelRect(const EditorViewportController &viewport,
                                          const Clip::ClipCommonProperties &properties, int row);
    [[nodiscard]] std::optional<ClipSnapshot> hitTest(const QPointF &position, double dpr) const;
    [[nodiscard]] std::optional<ClipSnapshot>
        framedClip(double dpr, bool touch = EditorPointer::touchAffordanceActive()) const;
    [[nodiscard]] bool clipHandlesVisible(
        double dpr, bool touch = EditorPointer::touchAffordanceActive()) const;
    [[nodiscard]] std::optional<ClipPresentation> presentation(int id, double dpr) const;
    [[nodiscard]] QList<ClipPresentation> pastePresentations(double dpr) const;
    [[nodiscard]] QRectF titleBandViewportRect(const ClipSnapshot &clip, double dpr) const;
    [[nodiscard]] std::optional<double> previewKeyAt(const ClipSnapshot &clip, QPointF position,
                                                     double dpr) const;

    bool append(const TrackClipRenderer &renderer);
    void invalidateAudio(int id);
    void invalidateTimeline();
    void setPastePreview(const TrackPastePreviewData &data, int tick, int row);
    bool clearPastePreview();

    void setEditingTitle(int id) {
        m_editingTitle = id;
    }

    int editingTitle() const {
        return m_editingTitle;
    }

    void setLeftMargin(double px) {
        m_leftMarginPx = px;
    }

private:
    struct PasteClip {
        TrackPastePreviewClip source;
        int row;
        std::shared_ptr<AudioWaveformSampler> sampler;
    };

    [[nodiscard]] ClipSnapshot geometry(const Clip::ClipCommonProperties &properties, int row,
                                        double dpr) const;
    [[nodiscard]] ClipSnapshot clipGeometry(const Clip &clip, int row, double dpr,
                                            bool copy = false) const;
    [[nodiscard]] ClipSnapshot pasteGeometry(const PasteClip &clip, double dpr) const;
    [[nodiscard]] QRectF drawArea(double dpr) const;
    [[nodiscard]] ClipPresentation presentationOf(const ClipSnapshot &clip, double dpr) const;
    void prepareClip(ClipSnapshot &snapshot, const Clip &clip, int sourceRow, double dpr);
    void preparePaste(ClipSnapshot &snapshot, const PasteClip &clip, double dpr);
    [[nodiscard]] AudioWaveformSampler::Result sampleAudioWaveform(AudioWaveformSampler &sampler,
                                                                   const AudioInfoModel &audioInfo,
                                                                   const ClipSnapshot &clip,
                                                                   double dpr) const;

    const EditorViewportController &m_viewport;
    const TrackClipGesture &m_gesture;
    int m_editingTitle = -1;
    double m_leftMarginPx = 0.0;
    QHash<int, std::shared_ptr<AudioWaveformSampler>> m_samplers;
    QVector<PasteClip> m_paste;
};
