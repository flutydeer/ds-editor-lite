#pragma once

#include "AudioWaveformSampler.h"
#include "SingingClipPreviewLayout.h"
#include "Global/AppGlobal.h"
#include "Model/AppStatus/EditorPreview.h"
#include <lite/ProjectModel/AppModel/Clip.h>
#include <QFontMetricsF>
#include <QImage>
#include <optional>

class AppColorPalette;
class EditorGlyphAtlas;
class EditorViewportController;
class TrackClipPaintCache;
struct EditorCanvasFrame;

struct TrackClipSnapshot {
    int id = -1;
    int trackIndex = -1;
    int colorIndex = 0;
    IClip::ClipType type = IClip::Generic;
    int contentStartTick = 0;
    int contentLength = 0;
    int visibleStartTick = 0;
    int visibleEndTick = 0;
    QRectF modelPhysicalRect;
    QRectF paintPhysicalRect;
    QString title;
    bool titleEditing = false;
    bool selected = false;
    bool active = false;
    bool muted = false;
    bool pastePreview = false;
    // Only loaded audio clips have waveform data.
    AppGlobal::AudioClipLoadState loadState = AppGlobal::AudioClipLoadState::Loaded;
    QVector<EditorPreview::Note> notes;
    AudioWaveformSampler::Result waveform;

    [[nodiscard]] QRectF previewRect(double dpr) const;
};

// All clips in a frame share the viewport, palette and drawing caches.
struct TrackClipRenderer {
    struct PianoRollPreview {
        QRectF bounds;
        SingingClipPreview::Layout layout;
        int contentStartTick;
        int visibleStartTick;
        int visibleEndTick;
        QColor border;
    };

    EditorCanvasFrame &frame;
    EditorGlyphAtlas &glyphs;
    TrackClipPaintCache &paint;
    const EditorViewportController &viewport;
    const AppColorPalette &palette;
    double dpr;
    QSizeF physicalSize;
    QPointF rasterCamera;
    QPointF windowPixelOrigin;
    std::optional<PianoRollPreview> &pianoRollPreview;
    QImage &muteIcon;
    QColor selectionBorder;
    QColor handleFill;
    QColor handleBorder;
    QColor handleGrip;
    QFont font;
    QFontMetricsF metrics{font};

    void append(const TrackClipSnapshot &clip) const;
    void appendHandles(const TrackClipSnapshot &clip) const;

private:
    void appendNotes(const TrackClipSnapshot &clip, const QRectF &preview,
                     const QColor &noteColor) const;
    void appendAudio(const TrackClipSnapshot &clip, const QRectF &preview,
                     const QColor &waveformColor) const;
};
