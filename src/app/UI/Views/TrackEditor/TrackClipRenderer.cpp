#include "TrackClipRenderer.h"
#include "ClipHandleGeometry.h"
#include "TrackClipPaintCache.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/WaveformMesh.h"
#include "UI/Views/Common/AudioLoadHint.h"
#include "UI/Views/Common/EditorCanvasFrame.h"
#include "UI/Views/Common/EditorHandleGeometry.h"
#include "UI/Views/Common/EditorGlyphAtlas.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorGeometry.h"
#include "UI/Views/Common/EditorViewportController.h"
#include <lite/GUI/Utils/IconUtils.h>
#include <algorithm>
#include <cmath>

QRectF TrackClipSnapshot::previewRect(double dpr) const {
    const auto titleHeight = EditorItemGeometry::clipTitleHeight * dpr;
    return paintPhysicalRect.adjusted(0, titleHeight, 0, 0);
}

void TrackClipRenderer::appendHandles(const TrackClipSnapshot &clip) const {
    const auto logicalModel =
        ClipHandleGeometry::viewportModelRect(clip.modelPhysicalRect, viewport.offset(), dpr);
    const auto model = EditorItemGeometry::scaledRect(logicalModel, dpr);
    EditorHandleGeometry::paint(frame.solidVertices, ClipHandleGeometry::innerRect(model, dpr),
                                ClipHandleGeometry::innerRadius(model, dpr), dpr, handleFill,
                                handleBorder, handleGrip, 0.0);
}

void TrackClipRenderer::append(const TrackClipSnapshot &clip) const {
    auto fill = clip.muted ? palette.clipMutedBackground()
                           : palette.clipBackground(clip.colorIndex);
    auto selectedFill =
        clip.muted ? fill : palette.clipBackgroundSelected(clip.colorIndex);
    auto transparent = clip.muted ? palette.clipMutedBackgroundTransparent()
                                  : palette.clipBackgroundTransparent(clip.colorIndex);
    auto foreground = clip.muted ? palette.clipMutedForeground()
                                 : palette.clipForeground(clip.colorIndex);
    auto border = clip.selected ? selectionBorder : clip.muted ? palette.clipMutedBorder() : fill;
    auto content = clip.muted ? palette.clipMutedContent()
                              : clip.selected ? selectedFill : fill;
    if (clip.pastePreview) {
        constexpr double opacity = 0.35;
        for (auto *color : {&fill, &selectedFill, &transparent, &foreground, &content, &border})
            color->setAlphaF(color->alphaF() * opacity);
    }
    const auto camera = viewport.offset() * dpr;
    const auto paintRect = clip.paintPhysicalRect.translated(-camera);
    const auto radius = EditorItemGeometry::clipCornerRadius * dpr;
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
    constexpr double titleInset = 4.0;
    constexpr double muteIconSize = 12.0;
    constexpr double muteIconGap = 3.0;
    const auto lineHeight = metrics.height() * dpr;
    const auto titleLineTop =
        hasPreview ? paintRect.top()
                   : paintRect.top() + (paintRect.height() - lineHeight) * 0.5;
    const auto mutedLeadWidth = clip.muted ? (muteIconSize + muteIconGap) * dpr : 0.0;
    const auto contentLeft = titleLeft + titleInset * dpr + mutedLeadWidth;
    const auto contentWidth = titleWidth - titleInset * dpr - mutedLeadWidth;
    const auto titleClipRect = QRectF(titleLeft, paintRect.top(), titleWidth,
                                      hasPreview ? titleHeight : paintRect.height());
    if (clip.muted && titleWidth >= (titleInset + muteIconSize) * dpr) {
        const auto iconSide = qMax(1, qRound(muteIconSize * dpr));
        if (muteIcon.isNull() || muteIcon.width() != iconSide) {
            muteIcon = IconUtils::renderTintedSvgPixmap(
                           QStringLiteral(":/svg/icons/speaker_mute_16_regular.svg"),
                           QSize(iconSide, iconSide), Qt::white, 1.0)
                           .toImage()
                           .convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
        if (!muteIcon.isNull()) {
            const QPointF iconTopLeft(titleLeft + titleInset * dpr,
                                      titleLineTop + (lineHeight - iconSide) * 0.5);
            const auto iconSpan = glyphs.appendImage(
                QStringLiteral("clipMuteIcon\n%1").arg(iconSide), muteIcon, iconTopLeft, foreground,
                titleClipRect, rasterCamera);
            frame.drawList.appendTexture(iconSpan, frame.solidVertices.size());
        }
    }
    // An open inline rename is the only place the name shows.
    if (!clip.titleEditing &&
        metrics.horizontalAdvance(clip.title) * dpr <= contentWidth &&
        metrics.height() * dpr <= titleHeight) {
        // The first glyph can antialias into the padding before its layout origin.
        const auto textClipLeft =
            clip.muted ? titleLeft + (titleInset + muteIconSize) * dpr : titleLeft;
        const QRectF textClip(textClipLeft, paintRect.top(),
                              titleWidth - (textClipLeft - titleLeft),
                              hasPreview ? titleHeight : paintRect.height());
        const QPointF textOrigin(contentLeft, titleLineTop);
        const auto textSpan = glyphs.appendText(
            clip.title, font, textOrigin, foreground, textClip,
            dpr, rasterCamera, windowPixelOrigin,
            titleColor, (textOrigin - modelRect.topLeft()) / dpr);
        frame.drawList.appendTexture(textSpan, frame.solidVertices.size());
    }

    if (!hasPreview || preview.width() < 16.0 * dpr || preview.height() < 32.0 * dpr)
        return;
    // Keep titles and audio status labels in atlas order even outside the viewport.
    const auto margin = EditorItemGeometry::clipBorderWidth * dpr * 0.5 + 1.0;
    if (clip.loadState == AppGlobal::AudioClipLoadState::Loaded &&
        !paintRect.adjusted(-margin, -margin, margin, margin)
             .intersects(QRectF(QPointF(), physicalSize)))
        return;
    if (clip.type == IClip::Singing && !clip.notes.isEmpty())
        appendNotes(clip, preview, content);
    else if (clip.type == IClip::Audio)
        appendAudio(clip, preview, content);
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
        EditorGeometry::appendAntialiasedRect(frame.solidVertices,
                                              QRectF(left, top, right - left, noteHeight),
                                              noteColor, rasterCamera);
    }

    if (clip.active) {
        pianoRollPreview = PianoRollPreview{preview, layout, clip.contentStartTick,
                                            clip.visibleStartTick, clip.visibleEndTick,
                                            clip.muted ? palette.clipMutedBorder()
                                                       : palette.clipBorder(clip.colorIndex)};
        frame.drawList.appendOverlay(frame.solidVertices.size());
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
            QVector<EditorSolidVertex> ringVertices;
            EditorGeometry::appendAntialiasedStroke(
                ringVertices, AudioLoadHint::trackCenterline(block.ringCenter, block.ringRadius),
                AudioLoadHint::ringStrokeWidth * dpr, trackColor);
            EditorGeometry::appendAntialiasedStroke(
                ringVertices,
                AudioLoadHint::arcCenterline(block.ringCenter, block.ringRadius,
                                             AudioLoadHint::clockMs()),
                AudioLoadHint::ringStrokeWidth * dpr, textColor);
            EditorGeometry::appendClippedTriangles(frame.solidVertices, ringVertices, labelRect);
            topLeft.setX(block.textLeft);
        }
        const auto textSpan = glyphs.appendText(
            text, font, topLeft, textColor, labelRect, dpr, rasterCamera,
            windowPixelOrigin);
        frame.drawList.appendTexture(textSpan, frame.solidVertices.size());
        return;
    }
    WaveformMesh::append(frame.solidVertices, clip.waveform, preview, waveformColor, dpr,
                         rasterCamera, viewport.offset());
}
