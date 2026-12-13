#include "PianoRollNoteRenderer.h"
#include "NoteHandleGeometry.h"
#include "NoteLyricPresentation.h"
#include "PianoRollCoord.h"
#include "PianoRollUtils.h"
#include "UI/Controls/PianoPaintUtils.h"
#include "UI/Views/Common/EditorGlyphAtlas.h"
#include "UI/Views/Common/EditorViewportController.h"
#include <lite/GUI/Utils/IconUtils.h>
#include <algorithm>

QColor NoteColors::previewColor(QColor color) {
    color.setAlphaF(color.alphaF() * 0.35);
    return color;
}

NoteColors NoteColors::preview() const {
    return {previewColor(fill), previewColor(border), previewColor(foreground),
            previewColor(compactFill)};
}

bool PianoRollNoteRenderer::compact() const {
    return NoteLyricPresentation::usesCompactRendering(viewport.horizontalScale());
}

void PianoRollNoteRenderer::appendShape(const QRectF &rect, const NoteColors &colors) const {
    const auto bounds = EditorItemGeometry::noteItemBounds(rect);
    if (compact()) {
        const auto inset = EditorItemGeometry::noteBorderWidth * 0.5;
        const QRectF body(bounds.left() + inset, bounds.top() + inset,
                          std::max(2.0, bounds.width() - 2 * inset),
                          std::max(2.0, bounds.height() - 2 * inset));
        EditorGeometry::appendRect(vertices, EditorItemGeometry::scaledRect(body, dpr),
                                   colors.compactFill);
        return;
    }
    if (rect.isEmpty())
        return;
    const auto physical =
        EditorItemGeometry::scaledRect(EditorItemGeometry::notePaintRect(bounds), dpr);
    const auto radius = EditorItemGeometry::adaptiveCornerRadius(
        physical, EditorItemGeometry::noteCornerRadius * dpr);
    const auto offset = roundedRects.size();
    EditorGeometry::appendOutlinedRectQuad(roundedRects, physical, radius,
                                           EditorItemGeometry::noteBorderWidth * dpr, colors.fill,
                                           colors.border);
    drawList.appendRoundedRect(offset, roundedRects.size() - offset, vertices.size());
}

void PianoRollNoteRenderer::appendHandles(const QRectF &modelRect, const QColor &fill,
                                          const QColor &border, const QColor &gripColor) const {
    // The inner ring follows the note edge. Only the outer edge has an outline.
    const auto physicalRect = QRectF(modelRect.topLeft() * dpr, modelRect.size() * dpr);
    const auto inner = NoteHandleGeometry::innerRect(physicalRect, dpr);
    if (inner.isEmpty())
        return;

    const auto logicalToPhysical = [this](const double logical) { return logical * dpr; };

    EditorGeometry::appendRoundedRectRing(
        vertices, inner, NoteHandleGeometry::innerRadius(physicalRect, dpr),
        logicalToPhysical(NoteHandleGeometry::sideBandWidth),
        logicalToPhysical(NoteHandleGeometry::capBandWidth), fill, 0.5);

    // Stroke only the outer edge
    const auto outlineInset = logicalToPhysical(NoteHandleGeometry::outlineWidth) * 0.5;
    const auto outer = NoteHandleGeometry::outerRect(physicalRect, dpr);
    EditorGeometry::appendRoundedRectStroke(
        vertices, outer.adjusted(outlineInset, outlineInset, -outlineInset, -outlineInset),
        NoteHandleGeometry::outerRadius(physicalRect, dpr) - outlineInset,
        logicalToPhysical(NoteHandleGeometry::outlineWidth), border);

    // The grip indicator line centered in each vertical band
    for (const auto right : {false, true}) {
        const auto grip = NoteHandleGeometry::gripRect(physicalRect, right, dpr);
        if (grip.isEmpty())
            continue;
        EditorGeometry::appendAntialiasedVerticalLine(vertices, grip.center().x(), grip.top(),
                                                      grip.bottom(), grip.width(), gripColor,
                                                      rasterCamera.x());
    }
}

void PianoRollNoteRenderer::appendText(const QRectF &rect, const QString &lyric,
                                      const QString &pronunciation, const NoteColors &colors,
                                      const QColor &pronunciationColor) const {
    const auto bounds = EditorItemGeometry::noteItemBounds(rect);
    const auto layout = NoteLyricPresentation::layout(bounds, lyric, font, viewport.horizontalScale());

    const auto physicalTextRect =
        QRectF(layout.textRect.topLeft() * dpr, layout.textRect.size() * dpr);
    const auto textTop =
        physicalTextRect.top() + (physicalTextRect.height() - metrics.height() * dpr) * 0.5;
    if (layout.isVisible()) {
        const auto lyricSpan = glyphAtlas.appendText(
            layout.displayText, font, QPointF(physicalTextRect.left(), textTop), colors.foreground,
            physicalTextRect, dpr, rasterCamera, windowPixelOrigin, colors.fill);
        drawList.appendTexture(lyricSpan, vertices.size());
    }

    if (pronunciation.isEmpty() ||
        metrics.horizontalAdvance(pronunciation) >= layout.textRect.width() ||
        metrics.height() >= layout.textRect.height()) {
        return;
    }
    const double inset = EditorItemGeometry::noteBorderWidth + 2.0;
    const auto pronunciationRect = EditorItemGeometry::scaledRect(
        NoteLyricPresentation::pronunciationBounds(rect).adjusted(inset, 0.0, -inset, 0.0), dpr);
    const auto textCenterY =
        pronunciationRect.top() / dpr + QFontMetricsF(pronunciationFont).height() / 2;
    const auto key = PianoRollCoord::keyForRow(viewport.sceneYToUnit(textCenterY));
    const auto rowColor =
        PianoPaintUtils::isWhiteKey(key) ? whiteKey : blackKey;
    const auto pronunciationSpan = glyphAtlas.appendText(
        pronunciation, pronunciationFont, pronunciationRect.topLeft(), pronunciationColor,
        pronunciationRect, dpr, rasterCamera, windowPixelOrigin, rowColor);
    drawList.appendTexture(pronunciationSpan, vertices.size());
}

void PianoRollNoteRenderer::appendErrorBadges(const QList<QPointF> &positions, QImage &icon,
                                             const QColor &ink) const {
    if (positions.isEmpty() || !ink.isValid() || !ink.alpha())
        return;
    const int side = qRound(PianoRollUtils::noteErrorBadgeSize().width() * dpr);
    if (icon.width() != side || icon.isNull()) {
        // White coverage lets the atlas tint each badge with the current theme.
        icon = IconUtils::renderTintedSvgPixmap(
                   QStringLiteral(":svg/icons/dismiss_circle_16_regular.svg"), QSize(side, side),
                   Qt::white, 1.0)
                   .toImage()
                   .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    if (icon.isNull())
        return;
    const auto key = QStringLiteral("noteErrorMark\n%1").arg(side);
    for (const auto &pos : positions) {
        const auto span = glyphAtlas.appendImage(key, icon, pos * dpr, ink, {}, rasterCamera);
        drawList.appendTexture(span, vertices.size());
    }
}
