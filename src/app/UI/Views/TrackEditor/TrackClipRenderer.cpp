#include "TrackClipRenderer.h"
#include "SingingClipPreviewLayout.h"
#include "TrackClipPaintCache.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/WaveformRhiUtils.h"
#include "UI/Views/Common/AudioLoadHint.h"
#include "UI/Views/Common/EditorCanvasFrame.h"
#include "UI/Views/Common/EditorGlyphAtlas.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorViewportController.h"
#include <algorithm>
#include <cmath>

QRectF TrackClipSnapshot::previewRect(double dpr) const {
    const auto titleHeight = EditorItemGeometry::clipTitleHeight * dpr;
    return paintPhysicalRect.adjusted(0, titleHeight, 0, 0);
}

void TrackClipRenderer::append(const TrackClipSnapshot &clip) const {
    auto fill = palette.clipBackground(clip.colorIndex);
    auto selectedFill = palette.clipBackgroundSelected(clip.colorIndex);
    auto transparent = palette.clipBackgroundTransparent(clip.colorIndex);
    auto foreground = palette.clipForeground(clip.colorIndex);
    auto border = clip.selected ? selectionBorder : fill;
    if (clip.pastePreview) {
        constexpr double opacity = 0.35;
        for (auto *color : {&fill, &selectedFill, &transparent, &foreground, &border})
            color->setAlphaF(color->alphaF() * opacity);
    }
    const auto camera = viewport.offset() * dpr;
    const auto paintRect = clip.paintPhysicalRect.translated(-camera);
    const auto radius = EditorItemGeometry::adaptiveCornerRadius(
        paintRect, EditorItemGeometry::clipCornerRadius * dpr);
    const auto titleHeight = EditorItemGeometry::clipTitleHeight * dpr;
    const auto preview = clip.previewRect(dpr).translated(-camera);
    const auto hasPreview =
        EditorItemGeometry::clipHasTitleStrip(EditorItemGeometry::scaledRect(paintRect, 1.0 / dpr));
    const auto titleColor = clip.selected ? selectedFill : fill;
    const auto band =
        hasPreview ? titleHeight - EditorItemGeometry::clipVerticalPadding * dpr : 0.0;
    const auto penWidth =
        clip.selected || clip.active ? EditorItemGeometry::clipBorderWidth * dpr : 0.0;
    paint.append(frame.solidVertices, paintRect, rasterCamera,
                       QRectF(QPointF(), physicalSize.toSize()).adjusted(-1, -1, 1, 1),
                       {hasPreview ? transparent : titleColor, titleColor, border, radius, band,
                        penWidth});

    const auto modelRect = clip.modelPhysicalRect.translated(-camera);
    const auto titleLeft =
        modelRect.left() > 0.0 ? paintRect.left() : EditorItemGeometry::clipHorizontalPadding * dpr;
    const auto titleWidth = modelRect.right() - std::max(0.0, modelRect.left()) -
                            EditorItemGeometry::clipBorderWidth * 2.0 * dpr;
    constexpr double iconWidth = 4.0;
    // An open inline rename is the only place the name shows.
    if (!clip.titleEditing &&
        metrics.horizontalAdvance(clip.title) * dpr + iconWidth * dpr <= titleWidth &&
        metrics.height() * dpr <= titleHeight) {
        const auto textTop =
            hasPreview ? paintRect.top()
                       : paintRect.top() + (paintRect.height() - metrics.height() * dpr) * 0.5;
        // The first glyph can antialias into the padding before its layout origin.
        const QRectF textClip(titleLeft, paintRect.top(), titleWidth,
                              hasPreview ? titleHeight : paintRect.height());
        const QPointF textOrigin(titleLeft + iconWidth * dpr, textTop);
        const auto textSpan = glyphs.appendText(
            clip.title, font, textOrigin, foreground, textClip,
            dpr, rasterCamera, windowPixelOrigin,
            titleColor, (textOrigin - modelRect.topLeft()) / dpr);
        frame.drawList.appendTexture(textSpan, frame.solidVertices.size());
    }

    if (!hasPreview || preview.width() < 16.0 * dpr || preview.height() < 32.0 * dpr)
        return;
    if (clip.type == IClip::Singing && !clip.notes.isEmpty())
        appendNotes(clip, preview, titleColor);
    else if (clip.type == IClip::Audio)
        appendAudio(clip, preview, titleColor);
}

void TrackClipRenderer::appendNotes(const TrackClipSnapshot &clip, const QRectF &preview,
                                    const QColor &noteColor) const {
    const auto physicalX = [this](double tick) {
        return (viewport.tickToSceneX(tick) - viewport.horizontalOffset()) * dpr;
    };
    const auto layout =
        SingingClipPreview::computeLayout(preview, SingingClipPreview::keyIndices(clip.notes),
                                          SingingClipPreview::maximumNoteHeight * dpr);
    const auto noteHeight = layout.noteHeight;
    const auto high = layout.highestKeyIndex;
    const auto contentTop = layout.contentTop;
    for (const auto &note : clip.notes) {
        const auto start = std::max(clip.visibleStartTick, clip.contentStartTick + note.rStart);
        const auto end =
            std::min(clip.visibleEndTick, clip.contentStartTick + note.rStart + note.length);
        if (end <= start)
            continue;
        const auto left = std::max(preview.left(), physicalX(start));
        const auto right = std::min(preview.right(), physicalX(end));
        if (right < -1.0 || left > physicalSize.width() + 1.0)
            continue;
        const auto top = contentTop + (high - note.keyIndex) * noteHeight;
        EditorRhiGeometry::appendAntialiasedRect(
            frame.solidVertices, QRectF(left, top, right - left, noteHeight), noteColor,
            rasterCamera);
    }

    if (clip.active && !pianoRollRect.isNull() && !pianoRollRect.isEmpty()) {
        const auto overlayStart = std::max(pianoRollRect.left() + clip.contentStartTick,
                                           static_cast<double>(clip.visibleStartTick));
        const auto overlayEnd = std::min(pianoRollRect.right() + clip.contentStartTick,
                                         static_cast<double>(clip.visibleEndTick));
        if (overlayEnd > overlayStart) {
            const auto overlayTop = contentTop + (high - pianoRollRect.bottom()) * noteHeight;
            const auto overlayBottom = contentTop + (high - pianoRollRect.top()) * noteHeight;
            const QRectF overlay(QPointF(physicalX(overlayStart), overlayTop),
                                 QPointF(physicalX(overlayEnd), overlayBottom));
            const auto overlayColor = palette.clipBorder(clip.colorIndex);
            const auto overlayRadius = EditorItemGeometry::adaptiveCornerRadius(
                overlay, EditorItemGeometry::clipCornerRadius * dpr);
            paint.append(frame.solidVertices, overlay, rasterCamera, preview,
                               {Qt::transparent, {}, overlayColor, overlayRadius, 0.0,
                                1.2 * dpr});
        }
    }
}

void TrackClipRenderer::appendAudio(const TrackClipSnapshot &clip, const QRectF &preview,
                                    const QColor &waveformColor) const {
    if (clip.loadState != AppGlobal::AudioClipLoadState::Loaded) {
        const auto isMissing = clip.loadState == AppGlobal::AudioClipLoadState::Missing;
        const auto textColor = AudioLoadHint::colorFor(clip.loadState, waveformColor);
        const auto text = AudioLoadHint::textFor(clip.loadState);
        const QSizeF textSize(std::ceil(metrics.horizontalAdvance(text) * dpr),
                              std::ceil(metrics.height() * dpr));
        // Centre inside the visible slice of the clip: on a long clip scrolled away from its
        // middle, the geometric centre is off-screen and the hint would never be seen.
        const auto labelRect = preview.intersected(QRectF(QPointF(), physicalSize));
        if (labelRect.isEmpty())
            return;
        auto topLeft =
            labelRect.center() - QPointF(textSize.width() * 0.5, textSize.height() * 0.5);
        if (!isMissing) {
            const auto block = AudioLoadHint::layout(labelRect, textSize.width(), dpr);
            auto trackColor = textColor;
            trackColor.setAlphaF(trackColor.alphaF() * AudioLoadHint::trackAlpha);
            QVector<EditorRhiSolidVertex> ringVertices;
            EditorRhiGeometry::appendAntialiasedStroke(
                ringVertices,
                AudioLoadHint::trackCenterline(block.ringCenter, block.ringRadius),
                AudioLoadHint::ringStrokeWidth * dpr, trackColor);
            EditorRhiGeometry::appendAntialiasedStroke(
                ringVertices,
                AudioLoadHint::arcCenterline(block.ringCenter, block.ringRadius,
                                             AudioLoadHint::clockMs()),
                AudioLoadHint::ringStrokeWidth * dpr, textColor);
            EditorRhiGeometry::appendClippedTriangles(frame.solidVertices, ringVertices,
                                                      labelRect);
            topLeft.setX(block.textLeft);
        }
        const auto textSpan = glyphs.appendText(
            text, font, topLeft, textColor, labelRect, dpr, rasterCamera,
            windowPixelOrigin);
        frame.drawList.appendTexture(textSpan, frame.solidVertices.size());
        return;
    }
    WaveformRhiUtils::appendWaveform(frame.solidVertices, clip.waveform, preview, waveformColor,
                                     dpr, rasterCamera, viewport.offset());
}
