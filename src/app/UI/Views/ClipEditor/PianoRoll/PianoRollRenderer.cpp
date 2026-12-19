#include "PianoRollRenderer.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditUtils.h"
#include <lite/Support/ObjectContext.h>
#include "PianoRollScene.h"
#include "PianoRollPitchEditor.h"
#include "PianoRollNoteEditor.h"
#include "PianoRollCanvasItem.h"
#include "UI/Views/Common/EditorRoundedRect.h"
#include "PianoRollNoteRenderer.h"
#include "UI/Controls/PianoPaintUtils.h"
#include "PianoRollUtils.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Utils/AppColorPalette.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include "UI/Views/ClipEditor/CurveRenderUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorGeometry.h"
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>
#include <lite/Support/MathUtils.h>
#include <QFontMetricsF>
#include <QLineF>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace ClipEditorGlobal;
using InlineEditField = PianoRollScene::InlineEditField;

namespace {
    constexpr float kPitchLineWidth = 1.5f;

    QList<PitchDisplayInterval> clippedCoverage(const QList<PitchDisplayInterval> &coverage,
                                                const double start, const double end) {
        QList<PitchDisplayInterval> result;
        for (const auto &interval : PitchDisplayStrategy::combineCoverage(coverage, {})) {
            const auto clippedStart = std::max(start, interval.startTick);
            const auto clippedEnd = std::min(end, interval.endTick);
            if (clippedEnd > clippedStart)
                result.append({clippedStart, clippedEnd});
        }
        return result;
    }

    QList<PitchDisplayInterval> subtractCoverage(const QList<PitchDisplayInterval> &base,
                                                 const QList<PitchDisplayInterval> &removed) {
        const auto normalizedBase = PitchDisplayStrategy::combineCoverage(base, {});
        const auto normalizedRemoved = PitchDisplayStrategy::combineCoverage(removed, {});
        QList<PitchDisplayInterval> result;
        for (const auto &interval : normalizedBase) {
            auto cursor = interval.startTick;
            for (const auto &cut : normalizedRemoved) {
                if (cut.endTick <= cursor)
                    continue;
                if (cut.startTick >= interval.endTick)
                    break;
                if (cut.startTick > cursor)
                    result.append({cursor, std::min(cut.startTick, interval.endTick)});
                cursor = std::max(cursor, cut.endTick);
                if (cursor >= interval.endTick)
                    break;
            }
            if (cursor < interval.endTick)
                result.append({cursor, interval.endTick});
        }
        return result;
    }

    QList<PitchDisplayInterval> intersectCoverage(const QList<PitchDisplayInterval> &first,
                                                  const QList<PitchDisplayInterval> &second) {
        const auto normalizedFirst = PitchDisplayStrategy::combineCoverage(first, {});
        const auto normalizedSecond = PitchDisplayStrategy::combineCoverage(second, {});
        QList<PitchDisplayInterval> result;
        qsizetype firstIndex = 0;
        qsizetype secondIndex = 0;
        while (firstIndex < normalizedFirst.size() && secondIndex < normalizedSecond.size()) {
            const auto &left = normalizedFirst[firstIndex];
            const auto &right = normalizedSecond[secondIndex];
            const auto start = std::max(left.startTick, right.startTick);
            const auto end = std::min(left.endTick, right.endTick);
            if (end > start)
                result.append({start, end});
            if (left.endTick < right.endTick)
                ++firstIndex;
            else
                ++secondIndex;
        }
        return result;
    }
}

PianoRollRenderer::PianoRollRenderer(const PianoRollScene &scene, const PianoRollNoteEditor &notes,
                                     const PianoRollPitchEditor &pitch)
    : m_scene(scene), m_notes(notes), m_pitch(pitch) {
    ObjectContext::connect(&ghostNotes, &GhostNoteSource::changed, m_scene.canvas, [this] {
        ghostLayer.markDirty();
        m_scene.scheduleSnapshot();
    });
}

void PianoRollRenderer::applyTheme() {
    const auto *theme = ThemeManager::instance();
    theme->applyColor(whiteKeyColor, ThemeToken::EditorCanvasAlternate);
    theme->applyColor(blackKeyColor, ThemeToken::PianoRollBlackRow);
    theme->applyColor(octaveDividerColor, ThemeToken::PianoRollOctaveDivider);
    theme->applyColor(noteSelectedBorderColor, ThemeToken::PianoRollNoteSelectedBorder);
    theme->applyColor(noteHandleFillColor, ThemeToken::PianoRollNoteHandleFill);
    theme->applyColor(noteHandleBorderColor, ThemeToken::PianoRollNoteHandleBorder);
    theme->applyColor(noteHandleGripColor, ThemeToken::PianoRollNoteHandleGrip);
    theme->applyColor(pronunciationTextColor, ThemeToken::PianoRollPronunciation);
    theme->applyColor(clipRangeOverlayColor, ThemeToken::PianoRollOverlay);
    theme->applyColor(paramOriginalCurveColor, ThemeToken::CurveOriginal);
    paramEditedCurveColor = theme->semanticColor(
        ThemeToken::PitchCurveEdited,
        theme->semanticColor(ThemeToken::CurveEdited, QColor(90, 205, 180, 210)));
    theme->applyColor(barLineColor, ThemeToken::EditorGridBar);
    theme->applyColor(beatLineColor, ThemeToken::EditorGridBeat);
    theme->applyColor(commonLineColor, ThemeToken::EditorGridSubdivision);
    theme->applyColor(playPosIndicatorColor, ThemeToken::EditorPlayhead);
    theme->applyColor(lastPlayPosIndicatorColor, ThemeToken::EditorLastPlayhead);
    theme->applyColor(rubberBandBorderColor, ThemeToken::EditorSelectionBorder);
    theme->applyColor(rubberBandFillColor, ThemeToken::EditorSelectionFill);
    theme->applyColor(anchorColor, ThemeToken::CurveAnchor);
    theme->applyColor(anchorSelectedColor, ThemeToken::CurveAnchorSelected);
    theme->applyColor(anchorCurveColor, ThemeToken::CurveAnchor);
    theme->applyColor(anchorPreviewColor, ThemeToken::CurveAnchorSelected);
    ghostLayer.markDirty();
    m_scene.scheduleSnapshot();
}

void PianoRollRenderer::appendPlaybackOverlay(QVector<EditorOverlayRect> &rects) const {
    if (m_scene.clip && m_scene.canvas->width() > 0 && m_scene.canvas->height() > 0) {
        const auto currentX =
            m_scene.viewport.tickToSceneX(m_scene.playbackPosition - m_scene.clip->start());
        m_scene.canvas->appendPlayhead(rects, currentX - m_scene.horizontalOffset(),
                                       playPosIndicatorColor);
    }
}

void PianoRollRenderer::rebuildSnapshot(EditorCanvasFrame &frame) {
    vertices = std::move(frame.solidVertices);
    vertices.clear();
    roundedRects = std::move(frame.roundedRects);
    roundedRects.clear();
    drawList = std::move(frame.drawList);
    drawList.clear();
    dpr = m_scene.canvas->deviceScale();
    const auto coordinates = m_scene.canvas->rasterCoordinates(m_scene.viewport.offset() * dpr);
    rasterCamera = coordinates.rasterCamera;
    windowPixelOrigin = coordinates.windowPixelOrigin;
    frame.physicalCameraOffset = coordinates.sceneGraphCamera;
    glyphAtlas.beginFrame();
    strokes.beginFrame(m_scene.canvas->physicalViewportSize(), rasterCamera, dpr);
    // Release the previous snapshot's share before the layer reuses its storage.
    frame.bars = QVector<EditorBar>();

    if (m_scene.clip && m_scene.canvas->width() > 0 && m_scene.canvas->height() > 0) {
        const auto localStart = m_scene.viewport.startTick();
        const auto localEnd = m_scene.viewport.endTick();
        const auto sceneTop = m_scene.verticalOffset();
        const auto sceneBottom = sceneTop + m_scene.canvas->physicalViewportSize().height() / dpr;

        appendBackground(localStart, localEnd, sceneTop, sceneBottom);
        appendTimeline(localStart, localEnd, sceneTop, sceneBottom);
        frame.bars = ghostLayer.ensureUpToDate(
            &ghostNotes, m_scene.clip->start(), m_scene.viewport.tickToSceneX(0.0),
            m_scene.pixelsPerTick(), noteHeight * m_scene.verticalScale(), dpr, localStart,
            localEnd, sceneTop, sceneBottom);
        frame.barGeneration = ghostLayer.generation();
        drawList.appendBars(frame.bars.size(), vertices.size());
        const PianoRollNoteRenderer renderer{vertices,
                                             roundedRects,
                                             drawList,
                                             glyphAtlas,
                                             m_scene.viewport,
                                             dpr,
                                             rasterCamera,
                                             windowPixelOrigin,
                                             m_scene.lyricFont(),
                                             m_scene.canvas->canvasFont(),
                                             whiteKeyColor,
                                             blackKeyColor};
        QList<QPointF> errorBadges;
        appendNotes(renderer, localStart, localEnd, errorBadges);
        appendPitch(localStart, localEnd);
        appendAnchors(localStart, localEnd);
        appendClipMask(localStart, localEnd, sceneTop, sceneBottom);
        if (!errorBadges.isEmpty()) {
            const auto ink =
                ThemeManager::instance()->semanticColor(ThemeToken::PianoRollNoteErrorMark);
            renderer.appendErrorBadges(errorBadges, noteErrorMarkIcon, ink);
        }
        if (const auto *note = m_notes.framedNote())
            renderer.appendHandles(m_scene.noteSceneRect(m_notes.displayedNote(*note)),
                                   noteHandleFillColor, noteHandleBorderColor, noteHandleGripColor);
        const auto lastX =
            (m_scene.lastPlaybackPosition - m_scene.clip->start()) * m_scene.pixelsPerTick();
        m_scene.canvas->appendPreviousPlayhead(
            vertices, lastX * dpr, m_scene.viewport.offset() * dpr, lastPlayPosIndicatorColor);
        appendRubberBand();
        appendSplitPreview();
    }
    noteHandleFrameShown = m_notes.noteHandleFrameVisible();
    frame.clearColor = whiteKeyColor;
    drawList.finish(vertices.size());
    frame.solidVertices = std::move(vertices);
    frame.roundedRects = std::move(roundedRects);
    frame.drawList = std::move(drawList);
    strokes.endFrame();
    glyphAtlas.populateTextureBatches(frame.textureBatches);
}

void PianoRollRenderer::appendLogicalRect(const QRectF &rect, const QColor &color) {
    EditorGeometry::appendRect(vertices, EditorItemGeometry::scaledRect(rect, dpr), color);
}

void PianoRollRenderer::appendPixelAlignedVerticalLine(const double x, const double top,
                                                       const double bottom, const QColor &color,
                                                       const double logicalWidth) {
    EditorGeometry::appendAntialiasedVerticalLine(vertices, x * dpr, top * dpr, bottom * dpr,
                                                  logicalWidth * dpr, color, rasterCamera.x());
}

void PianoRollRenderer::appendPixelAlignedHorizontalLine(const double y, const double left,
                                                         const double right, const QColor &color) {
    EditorGeometry::appendAntialiasedHorizontalLine(
        vertices, y * dpr, (left - 0.5) * dpr, (right + 0.5) * dpr, dpr, color, rasterCamera.y());
}

void PianoRollRenderer::appendBackground(const double localStart, const double localEnd,
                                         const double sceneTop, const double sceneBottom) {
    const auto left = localStart * m_scene.pixelsPerTick();
    const auto right = localEnd * m_scene.pixelsPerTick();
    const auto white = whiteKeyColor;
    const auto black = blackKeyColor;
    const auto octave = octaveDividerColor;
    appendLogicalRect(QRectF(left, sceneTop, right - left, sceneBottom - sceneTop), white);

    const auto firstKey =
        std::min(127, static_cast<int>(std::ceil(127.0 - m_scene.viewport.sceneYToUnit(sceneTop))));
    const auto lastKey = std::max(
        0, static_cast<int>(std::floor(127.0 - m_scene.viewport.sceneYToUnit(sceneBottom))));
    const auto rowHeight = noteHeight * m_scene.verticalScale();
    for (int key = firstKey; key >= lastKey; --key) {
        const auto y = m_scene.viewport.unitToSceneY(127 - key);
        EditorGeometry::appendAntialiasedRect(
            vertices, {left * dpr, y * dpr, (right - left) * dpr, rowHeight * dpr},
            PianoPaintUtils::isWhiteKey(key) ? white : black, rasterCamera);
        if ((key + 1) % 12 == 0)
            appendPixelAlignedHorizontalLine(y, left, right, octave);
    }
}

void PianoRollRenderer::appendTimeline(const double localStart, const double localEnd,
                                       const double sceneTop, const double sceneBottom) {
    const auto globalStart = localStart + m_scene.clip->start();
    const auto globalEnd = localEnd + m_scene.clip->start();
    const auto width = std::max(1.0, (localEnd - localStart) * m_scene.pixelsPerTick());
    const auto bar = barLineColor;
    const auto beat = beatLineColor;
    const auto common = commonLineColor;
    timelineEmitter.emitLines(
        appModel->timeline(), appStatus->pianoRollQuantize, globalStart, globalEnd, width, bar,
        beat, common, [this, sceneTop, sceneBottom](const int tick, const QColor &color) {
            const auto x = (tick - m_scene.clip->start()) * m_scene.pixelsPerTick();
            appendPixelAlignedVerticalLine(x, sceneTop, sceneBottom, color);
        });
}

void PianoRollRenderer::appendNotes(const PianoRollNoteRenderer &renderer, double localStart,
                                    double localEnd, QList<QPointF> &errorBadges) const {
    const auto &palette = *AppColorPalette::instance();
    const auto normalFill = palette.noteBackground(m_scene.trackColorIndex);
    const auto selectedFill = palette.noteBackgroundSelected(m_scene.trackColorIndex);
    const auto overlappedBorder = palette.noteBorderOverlapped(m_scene.trackColorIndex);
    const auto editingBorder = palette.noteBorderEditingPitch(m_scene.trackColorIndex);
    const NoteColors normal{normalFill, palette.noteBorder(m_scene.trackColorIndex),
                            palette.noteForeground(m_scene.trackColorIndex), normalFill};
    const NoteColors selectedStyle{selectedFill, noteSelectedBorderColor, normal.foreground,
                                   selectedFill};
    const NoteColors overlap{
        palette.noteBackgroundOverlapped(m_scene.trackColorIndex), overlappedBorder,
        palette.noteForegroundOverlapped(m_scene.trackColorIndex), overlappedBorder};
    const NoteColors editing{
        palette.noteBackgroundEditingPitch(m_scene.trackColorIndex), editingBorder,
        palette.noteForegroundEditingPitch(m_scene.trackColorIndex), editingBorder};
    const auto &errors = m_scene.clip->noteInferenceErrors();
    const auto pronunciationColor = pronunciationTextColor;
    const auto editedColor = palette.phonemeEdited(m_scene.trackColorIndex);
    const auto editingPitch = EditorViewGlobal::isPitchEditMode(m_scene.editMode);
    // Notes are ordered by start time. Include both ends of a move or shared resize.
    const auto earliestEnd = localStart - std::max(0, m_notes.tickDelta());
    const auto latestStart = localEnd - std::min(0, m_notes.tickDelta());
    for (const auto *note : m_scene.clip->notes()) {
        if (note->localStart() > latestStart)
            break;
        if (note->localStart() + note->length() < earliestEnd || m_notes.erased(note->id()))
            continue;
        const auto projected = m_notes.displayedNote(*note);
        if (projected.rStart + projected.length < localStart || projected.rStart > localEnd)
            continue;
        const auto rect = m_scene.noteSceneRect(projected);
        if (errors.contains(note->id()))
            errorBadges.append(PianoRollUtils::noteErrorBadgeRect(rect).topLeft());
        const bool selected = m_notes.selected(note->id());
        const auto &colors = selected             ? selectedStyle
                             : note->overlapped() ? overlap
                             : editingPitch       ? editing
                                                  : normal;
        renderer.appendShape(rect, colors);
        const auto field = m_scene.inlineEditingNoteId == note->id() ? m_scene.inlineEditField
                                                                     : InlineEditField::None;
        if (renderer.compact() || field == InlineEditField::Lyric)
            continue;
        const auto pronunciation = note->pronunciation();
        const auto text =
            field == InlineEditField::Pronunciation ? QString() : pronunciation.result();
        renderer.appendText(rect, note->lyric(), text, colors,
                            pronunciation.isEdited() ? editedColor : pronunciationColor);
    }

    if (const auto drawing = m_notes.draft()) {
        const auto rect = m_scene.noteSceneRect(*drawing);
        renderer.appendShape(rect, selectedStyle);
        if (!renderer.compact())
            renderer.appendText(rect, PianoRollUtils::defaultLyricForNewNote(m_scene.clip), {},
                                selectedStyle, pronunciationColor);
    }
    if (m_notes.showingCopies())
        appendCopyGhosts(renderer, localStart, localEnd, normal.preview(),
                         NoteColors::previewColor(pronunciationColor));
    if (!m_notes.pastePreview().isEmpty())
        appendPastePreview(renderer, localStart, localEnd, normal.preview(), overlap.preview(),
                           NoteColors::previewColor(pronunciationColor),
                           NoteColors::previewColor(editedColor));
}

void PianoRollRenderer::appendPastePreview(const PianoRollNoteRenderer &renderer, double localStart,
                                           double localEnd, const NoteColors &normal,
                                           const NoteColors &overlap,
                                           const QColor &pronunciationNormal,
                                           const QColor &pronunciationEdited) const {
    for (const auto &note : m_notes.pastePreview()) {
        const auto noteEnd = note.localStart + note.length;
        if (noteEnd < localStart || note.localStart > localEnd)
            continue;
        const QRectF rect(m_scene.viewport.tickToSceneX(note.localStart),
                          m_scene.viewport.unitToSceneY(127 - note.keyIndex),
                          note.length * m_scene.pixelsPerTick(),
                          noteHeight * m_scene.verticalScale());
        const auto &colors = note.overlapped ? overlap : normal;
        renderer.appendShape(rect, colors);
        if (!renderer.compact())
            renderer.appendText(rect, note.lyric, note.pronunciation, colors,
                                note.pronunciationEdited ? pronunciationEdited
                                                         : pronunciationNormal);
    }
}

// The duplicates have no model identity until the drag commits.
void PianoRollRenderer::appendCopyGhosts(const PianoRollNoteRenderer &renderer, double localStart,
                                         double localEnd, const NoteColors &colors,
                                         const QColor &pronunciation) const {
    for (const auto id : appStatus->selectedNotes.get()) {
        const auto *note = m_scene.clip->findNoteById(id);
        if (!note)
            continue;
        const auto copy = m_notes.projectedNote(*note);
        if (copy.rStart + copy.length < localStart || copy.rStart > localEnd)
            continue;
        const auto rect = m_scene.noteSceneRect(copy);
        renderer.appendShape(rect, colors);
        if (!renderer.compact())
            renderer.appendText(rect, note->lyric(), note->pronunciation().result(), colors,
                                pronunciation);
    }
}

const AnchorEditor::AnchorOverlayState &PianoRollRenderer::anchorOverlayState() const {
    return m_pitch.anchorController.state();
}

void PianoRollRenderer::appendPitch(const double localStart, const double localEnd) {
    const auto *pitch = m_scene.clip->params.getParamByName(ParamInfo::Pitch);
    if (!pitch)
        return;
    const auto original = AppModelUtils::getDrawCurves(pitch->curves(Param::Original));
    const auto edited = m_pitch.pitchEditing() || m_pitch.pitchTransformActive()
                            ? m_pitch.preview()
                            : AppModelUtils::getDrawCurves(pitch->curves(Param::Edited));
    const auto anchorCoverage = PitchDisplayStrategy::anchorCoverage(anchorOverlayState());
    const auto mode = PitchDisplayStrategy::displayModeForEditMode(m_scene.editMode);
    const auto layers = PitchDisplayStrategy::displayLayers(mode, edited, anchorCoverage);

    const QList<DrawCurve *> *merged = nullptr;
    if (std::any_of(layers.cbegin(), layers.cend(), [](const PitchDisplayLayer &layer) {
            return layer.curveSource == PitchDisplayCurveSource::Merged;
        })) {
        merged = &m_pitch.mergedCurves(original, edited);
    }
    for (const auto &layer : layers) {
        const QList<DrawCurve *> *curves = nullptr;
        switch (layer.curveSource) {
            case PitchDisplayCurveSource::Original:
                curves = &original;
                break;
            case PitchDisplayCurveSource::Edited:
                curves = &edited;
                break;
            case PitchDisplayCurveSource::Merged:
                curves = merged;
                break;
        }
        auto color = layer.colorRole == PitchDisplayColorRole::Original ? paramOriginalCurveColor
                                                                        : paramEditedCurveColor;
        color.setAlpha(std::min(color.alpha(), layer.maximumAlpha));
        appendPitchLayer(*curves, localStart, localEnd, color, layer.hiddenCoverage,
                         layer.dashedCoverage);
    }
    appendPitchTransformOverlay();
}

void PianoRollRenderer::appendPitchTransformOverlay() {
    if (!m_pitch.pitchTransformEnabled() || !m_pitch.pitchTransformActive() ||
        !m_pitch.transform().bounds().isValid()) {
        return;
    }

    const auto top = m_scene.verticalOffset();
    const auto height = m_scene.canvas->height();
    const auto overlay =
        CurveTransform::overlay(m_pitch.transform().bounds(), top, height,
                                [this](int tick) { return tick * m_scene.pixelsPerTick(); });
    const auto &[c, a, b, d] = overlay.x;
    const auto *theme = ThemeManager::instance();

    const auto shoulderColor = theme->semanticColor(ThemeToken::EditorTransformShoulderFill);
    const auto targetColor = theme->semanticColor(ThemeToken::EditorTransformTargetFill);
    appendLogicalRect(QRectF(c, top, a - c, height), shoulderColor);
    appendLogicalRect(QRectF(a, top, b - a, height), targetColor);
    appendLogicalRect(QRectF(b, top, d - b, height), shoulderColor);

    constexpr double boundaryLineWidth = CurveTransform::Overlay::strokeWidth;
    const auto boundaryColor = theme->semanticColor(ThemeToken::EditorTransformBoundary);
    const auto boundaryHoverColor = theme->semanticColor(ThemeToken::EditorTransformBoundaryHover);
    int boundaryIndex = 0;
    for (const auto x : {c, a, b, d}) {
        appendPixelAlignedVerticalLine(
            x, top, top + height,
            boundaryIndex == m_pitch.hoveredBoundary() ? boundaryHoverColor : boundaryColor,
            boundaryLineWidth);
        ++boundaryIndex;
    }

    if (m_pitch.transform().phase() != CurveTransform::Phase::Adjusting &&
        m_pitch.transform().phase() != CurveTransform::Phase::Transforming) {
        return;
    }

    const auto sceneHandle = overlay.factorHandle();
    const QRectF physicalHandle(sceneHandle.topLeft() * dpr, sceneHandle.size() * dpr);
    const auto offset = roundedRects.size();
    EditorGeometry::appendOutlinedRectQuad(
        roundedRects, physicalHandle, CurveTransform::Overlay::handleRadius * dpr,
        boundaryLineWidth * dpr, theme->semanticColor(ThemeToken::EditorTransformHandleFill),
        theme->semanticColor(ThemeToken::EditorTransformHandleBorder));
    drawList.appendRoundedRect(offset, roundedRects.size() - offset, vertices.size());

    const auto text = QString::number(qRound(m_pitch.transform().factor() * 100.0)) + "%";
    const auto font = m_scene.canvas->canvasFont();
    const QFontMetricsF metrics(font);
    const auto textWidth = metrics.horizontalAdvance(text) * dpr;
    const auto textHeight = metrics.height() * dpr;
    const QPointF textPosition(physicalHandle.center().x() - textWidth * 0.5,
                               physicalHandle.center().y() - textHeight * 0.5);
    const auto span = glyphAtlas.appendText(
        text, font, textPosition, theme->semanticColor(ThemeToken::EditorTransformHandleText),
        physicalHandle, dpr, rasterCamera, windowPixelOrigin);
    drawList.appendTexture(span, vertices.size());
}

QVector<QPointF> PianoRollRenderer::pitchCurvePoints(const DrawCurve &curve,
                                                     const double localStart,
                                                     const double localEnd) const {
    const auto &values = curve.values();
    const auto start = curve.localStart();
    const auto indices =
        CurveRenderUtils::sampleCurve(curve, localStart, localEnd, m_scene.pixelsPerTick(), dpr)
            .pointIndices;
    if (indices.isEmpty())
        return {};

    QVector<QPointF> points;
    points.reserve(indices.size());
    for (const auto index : indices) {
        const auto tick = start + index * curve.step;
        const auto x = tick * m_scene.pixelsPerTick();
        const auto value = MathUtils::clip(values.at(index), 0, 12700);
        const auto y = m_scene.viewport.unitToSceneY((12700 - value + 50) / 100.0);
        points.append(QPointF(x, y) * dpr);
    }
    return points;
}

void PianoRollRenderer::appendCurveMask(const QVector<QPointF> &points, const QColor &color,
                                        const QPen &pen, const QVector<quint8> &coverage) {
    for (const auto &tile : strokes.render(points, pen, coverage)) {
        const auto span =
            glyphAtlas.appendFrameMask(tile.mask, rasterCamera + tile.viewportOrigin, color);
        drawList.appendTexture(span, vertices.size());
    }
}

QVector<quint8>
    PianoRollRenderer::pitchColumnCoverage(const QList<PitchDisplayInterval> &intervals) const {
    if (intervals.isEmpty())
        return {};
    QVector<quint8> columns(m_scene.canvas->physicalViewportSize().width());
    const auto scale = m_scene.pixelsPerTick() * dpr;
    for (const auto &interval : intervals) {
        const auto left = std::max(0.0, interval.startTick * scale - rasterCamera.x());
        const auto right =
            std::min(qreal(columns.size()), interval.endTick * scale - rasterCamera.x());
        if (left >= right)
            continue;
        const auto pastLast = qCeil(right);
        for (int x = qFloor(left); x < pastLast; ++x) {
            const auto overlap = std::min(qreal(x + 1), right) - std::max(qreal(x), left);
            columns[x] = quint8(std::min(255, int(columns[x]) + qRound(overlap * 255)));
        }
    }
    return columns;
}

void PianoRollRenderer::appendPitchLayer(const QList<DrawCurve *> &curves, const double localStart,
                                         const double localEnd, const QColor &color,
                                         const QList<PitchDisplayInterval> &hiddenCoverage,
                                         const QList<PitchDisplayInterval> &dashedCoverage) {
    if (curves.isEmpty())
        return;
    const auto edgeMargin = 2.0 / m_scene.pixelsPerTick();
    const QList<PitchDisplayInterval> viewport{
        {localStart - edgeMargin, localEnd + edgeMargin}
    };
    const auto hidden = clippedCoverage(hiddenCoverage, localStart, localEnd);
    const auto visible = subtractCoverage(viewport, hidden);
    const auto dashed =
        intersectCoverage(visible, clippedCoverage(dashedCoverage, localStart, localEnd));
    const auto solidColumns = pitchColumnCoverage(subtractCoverage(visible, dashed));
    const auto dashedColumns = pitchColumnCoverage(dashed);
    const QPen solidPen(Qt::white, kPitchLineWidth, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
    auto dashedPen = solidPen;
    dashedPen.setDashPattern({4, 3});
    for (const auto *curve : curves) {
        if (!curve || curve->localEndTick() < localStart)
            continue;
        if (curve->localStart() > localEnd)
            break;
        const auto points = pitchCurvePoints(*curve, localStart, localEnd);
        if (points.size() < 2)
            continue;
        if (!solidColumns.isEmpty())
            appendCurveMask(points, color, solidPen, solidColumns);
        if (!dashedColumns.isEmpty())
            appendCurveMask(points, color, dashedPen, dashedColumns);
    }
}

QPointF PianoRollRenderer::anchorNodeScenePosition(const AnchorNode *node) const {
    return {node->pos() * m_scene.pixelsPerTick(),
            m_scene.viewport.unitToSceneY((12700 - node->value() + 50) / 100.0)};
}

void PianoRollRenderer::appendAnchorStroke(const QList<AnchorNode *> &nodes,
                                           const double localStart, const double localEnd,
                                           const QColor &color, const bool dashed) {
    if (nodes.size() < 2)
        return;

    QVector<QPointF> points;
    for (int i = 0; i + 1 < nodes.size(); ++i) {
        auto *first = nodes.at(i);
        auto *second = nodes.at(i + 1);
        if (second->pos() < localStart || first->pos() > localEnd)
            continue;

        auto interpolator =
            AnchorCurve::createInterpolator(first, second, i > 0 ? nodes.at(i - 1) : nullptr,
                                            i + 2 < nodes.size() ? nodes.at(i + 2) : nullptr);
        const auto startTick = std::max<double>(first->pos(), localStart);
        const auto endTick = std::min<double>(second->pos(), localEnd);
        if (endTick < startTick)
            continue;

        auto sceneX = startTick * m_scene.pixelsPerTick();
        const auto endSceneX = endTick * m_scene.pixelsPerTick();
        double step = 2.0;
        double previousY = 0.0;
        bool firstPoint = points.isEmpty();
        while (sceneX <= endSceneX) {
            const auto tick = sceneX / m_scene.pixelsPerTick();
            const auto value = std::clamp(interpolator.evaluate(tick), 0.0, 12700.0);
            const auto sceneY = m_scene.viewport.unitToSceneY((12700.0 - value + 50.0) / 100.0);
            const auto point = QPointF(sceneX, sceneY) * dpr;
            if (points.isEmpty() || QLineF(points.constLast(), point).length() > 0.01)
                points.append(point);
            if (!firstPoint) {
                const auto deltaY = std::abs(sceneY - previousY) * dpr;
                step = deltaY > 4.0 ? 0.5 : deltaY > 2.0 ? 1.0 : 2.0;
            }
            firstPoint = false;
            previousY = sceneY;
            sceneX += step / dpr;
        }

        const auto value = std::clamp(interpolator.evaluate(endTick), 0.0, 12700.0);
        const auto endpoint =
            QPointF(endSceneX, m_scene.viewport.unitToSceneY((12700.0 - value + 50.0) / 100.0)) *
            dpr;
        if (points.isEmpty() || QLineF(points.constLast(), endpoint).length() > 0.01)
            points.append(endpoint);
    }

    if (points.size() < 2)
        return;
    appendCurveMask(points, color,
                    QPen(Qt::white, kPitchLineWidth, dashed ? Qt::DashLine : Qt::SolidLine));
}

void PianoRollRenderer::appendAnchorNode(const AnchorNode *node, const QColor &color,
                                         const bool emphasized) {
    const auto center = anchorNodeScenePosition(node) * dpr - rasterCamera;
    const auto extent = qCeil((emphasized ? 6.75 : 2.0) * dpr + 1);
    if (center.x() < -extent || center.y() < -extent ||
        center.x() > m_scene.canvas->width() * dpr + extent ||
        center.y() > m_scene.canvas->height() * dpr + extent)
        return;

    const int side = 2 * extent + 1;
    const int phases = std::clamp(1024 / side, 1, 16);
    if (dpr != anchorMaskDpr) {
        anchorMasks = {};
        anchorMaskDpr = dpr;
    }
    auto &mask = anchorMasks[emphasized ? 1 : 0];
    if (mask.isNull()) {
        mask = QImage(side * phases, side * phases, QImage::Format_RGBA8888_Premultiplied);
        mask.fill(Qt::transparent);
        mask.setDevicePixelRatio(dpr);
        QPainter painter(&mask);
        painter.setRenderHint(QPainter::Antialiasing);
        for (int y = 0; y < phases; ++y) {
            for (int x = 0; x < phases; ++x) {
                const QPointF origin(x * side + extent + qreal(x) / phases,
                                     y * side + extent + qreal(y) / phases);
                painter.setPen(Qt::NoPen);
                painter.setBrush(Qt::white);
                painter.drawEllipse(origin / dpr, 2, 2);
                if (emphasized) {
                    painter.setPen(QPen(Qt::white, 1.5));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawEllipse(origin / dpr, 6, 6);
                }
            }
        }
    }
    // Choose an atlas cell by the subpixel position. Panning only updates
    // the texture coordinates attached to the marker's quad.
    const auto subpixel = (center * phases).toPoint();
    const QPoint pixel(qFloor(qreal(subpixel.x()) / phases), qFloor(qreal(subpixel.y()) / phases));
    const auto cell = (subpixel - pixel * phases) * side;
    const auto topLeft = rasterCamera + pixel - QPoint(extent, extent);
    const auto span =
        glyphAtlas.appendFrameMask(mask, topLeft, color, QRect(cell, QSize(side, side)));
    drawList.appendTexture(span, vertices.size());
}

void PianoRollRenderer::appendAnchorCurve(AnchorCurve *curve, const double localStart,
                                          const double localEnd, const QColor &curveColor,
                                          const QColor &nodeColor, const bool active,
                                          const AnchorEditor::AnchorOverlayState &state) {
    if (!curve)
        return;
    const auto nodes = PitchDisplayStrategy::anchorCurveNodes(curve, state);
    appendAnchorStroke(nodes, localStart, localEnd, curveColor);
    for (auto *node : nodes) {
        const auto selected = active && state.selectedNodes.contains(node);
        const auto hovered = active && node == state.hoveredNode;
        appendAnchorNode(node, selected ? anchorSelectedColor : nodeColor, selected || hovered);
    }
}

void PianoRollRenderer::appendAnchorPreview(const double localStart, const double localEnd,
                                            const AnchorEditor::AnchorOverlayState &state) {
    if (!state.editing || state.dragging || !state.cursorInView)
        return;

    if (state.showMergePreview && state.currentCurve && state.mergeCandidateCurve) {
        auto previewColor = anchorPreviewColor;
        previewColor.setAlpha(PitchDisplayStrategy::anchorInteractionPreviewAlpha());
        auto nodes = state.currentCurve->nodes().toList();
        nodes.append(state.mergeCandidateCurve->nodes().toList());
        std::sort(nodes.begin(), nodes.end(), [](const AnchorNode *left, const AnchorNode *right) {
            return left->pos() < right->pos();
        });
        appendAnchorStroke(nodes, localStart, localEnd, previewColor, true);
        return;
    }
    if (!state.showPreview || !state.previewCurve)
        return;

    auto previewColor = anchorPreviewColor;
    previewColor.setAlpha(PitchDisplayStrategy::anchorPreviewAlpha());
    auto nodes = state.previewCurve->nodes().toList();
    AnchorNode virtualNode(state.previewTick,
                           m_pitch.anchorValueAtSceneY(state.previewScenePos.y()));
    const auto insertion = AnchorEditor::anchorInsertionLayout(nodes, virtualNode.pos());
    if (insertion.index < nodes.size() && nodes.at(insertion.index)->pos() == virtualNode.pos()) {
        return;
    }
    std::optional<AnchorNode> previousNode;
    if (insertion.previousInterpolation) {
        const auto previousIndex = insertion.index - 1;
        previousNode.emplace(*nodes.at(previousIndex));
        previousNode->setInterpMode(*insertion.previousInterpolation);
        nodes[previousIndex] = &*previousNode;
    }
    virtualNode.setInterpMode(insertion.interpolation);
    nodes.insert(insertion.index, &virtualNode);
    appendAnchorStroke(nodes, localStart, localEnd, previewColor, true);
    appendAnchorNode(&virtualNode, previewColor, false);
}

void PianoRollRenderer::appendAnchorDragPreview(const double localStart, const double localEnd,
                                                const AnchorEditor::AnchorOverlayState &state) {
    if (!state.dragging || state.dragNodeInfos.isEmpty())
        return;
    QSet<AnchorCurve *> targets;
    for (const auto &info : state.dragNodeInfos) {
        if (info.targetCurve)
            targets.insert(info.targetCurve);
    }
    auto previewColor = anchorPreviewColor;
    previewColor.setAlpha(PitchDisplayStrategy::anchorInteractionPreviewAlpha());
    for (auto *target : targets) {
        auto nodes = target->nodes().toList();
        QList<AnchorNode *> dragged;
        for (const auto &info : state.dragNodeInfos) {
            if (info.targetCurve != target)
                continue;
            auto it = std::lower_bound(nodes.begin(), nodes.end(), info.node,
                                       [](const AnchorNode *left, const AnchorNode *right) {
                                           return left->pos() < right->pos();
                                       });
            nodes.insert(it, info.node);
            dragged.append(info.node);
        }
        appendAnchorStroke(nodes, localStart, localEnd, previewColor, true);
        for (auto *node : dragged)
            appendAnchorNode(node, previewColor, false);
    }
}

void PianoRollRenderer::appendAnchorSelectionRect(const AnchorEditor::AnchorOverlayState &state) {
    if (!state.selecting)
        return;
    const auto sceneRect = state.selectionSceneRect.normalized();
    auto fill = anchorPreviewColor;
    fill.setAlpha(PitchDisplayStrategy::anchorSelectionFillAlpha());
    auto border = anchorPreviewColor;
    border.setAlpha(PitchDisplayStrategy::anchorSelectionBorderAlpha());
    appendSelectionBox(sceneRect, fill, border);
}

void PianoRollRenderer::appendAnchors(const double localStart, const double localEnd) {
    const auto mode = PitchDisplayStrategy::displayModeForEditMode(m_scene.editMode);
    const auto active = mode == PitchDisplayMode::Anchor;
    auto nodeColor = anchorColor;
    auto curveColor = anchorCurveColor;
    const auto opacity = PitchDisplayStrategy::anchorOpacity(mode);
    nodeColor.setAlpha(std::min(nodeColor.alpha(), opacity.nodeMaximumAlpha));
    curveColor.setAlpha(std::min(curveColor.alpha(), opacity.curveMaximumAlpha));
    const auto &state = anchorOverlayState();
    if (active) {
        appendAnchorPreview(localStart, localEnd, state);
        appendAnchorDragPreview(localStart, localEnd, state);
    }
    for (auto *curve : state.visibleCurves)
        appendAnchorCurve(curve, localStart, localEnd, curveColor, nodeColor, active, state);
    if (active)
        appendAnchorSelectionRect(state);
}

void PianoRollRenderer::appendClipMask(const double localStart, const double localEnd,
                                       const double sceneTop, const double sceneBottom) {
    const auto color = clipRangeOverlayColor;
    const auto clipStart = static_cast<double>(m_scene.clip->clipStart());
    const auto clipEnd = clipStart + m_scene.clip->clipLen();
    if (localStart < clipStart) {
        const auto end = std::min(localEnd, clipStart);
        appendLogicalRect(QRectF(localStart * m_scene.pixelsPerTick(), sceneTop,
                                 (end - localStart) * m_scene.pixelsPerTick(),
                                 sceneBottom - sceneTop),
                          color);
    }
    if (localEnd > clipEnd) {
        const auto start = std::max(localStart, clipEnd);
        appendLogicalRect(QRectF(start * m_scene.pixelsPerTick(), sceneTop,
                                 (localEnd - start) * m_scene.pixelsPerTick(),
                                 sceneBottom - sceneTop),
                          color);
    }
}

void PianoRollRenderer::appendSelectionBox(const QRectF &sceneRect, const QColor &fill,
                                           const QColor &border) {
    const auto physical = EditorItemGeometry::scaledRect(sceneRect, dpr);
    const auto offset = roundedRects.size();
    EditorGeometry::appendOutlinedRectQuad(roundedRects, physical,
                                           EditorRoundedRect::selectionRadius * dpr,
                                           EditorRoundedRect::selectionWidth * dpr, fill, border);
    drawList.appendRoundedRect(offset, roundedRects.size() - offset, vertices.size());
}

void PianoRollRenderer::appendRubberBand() {
    const auto band = m_notes.selectionRect();
    if (!band)
        return;
    auto sceneRect = *band;
    if (m_scene.editMode == IntervalSelect) {
        sceneRect.setTop(0.0);
        sceneRect.setBottom(m_scene.sceneHeight());
        appendLogicalRect(sceneRect, rubberBandFillColor);
        for (auto x : {sceneRect.left(), sceneRect.right()})
            appendPixelAlignedVerticalLine(x, sceneRect.top(), sceneRect.bottom(),
                                           rubberBandBorderColor,
                                           EditorRoundedRect::selectionWidth);
    } else {
        appendSelectionBox(sceneRect, rubberBandFillColor, rubberBandBorderColor);
    }
}

void PianoRollRenderer::appendSplitPreview() {
    // The context menu can preview a split with any tool selected.
    const auto split = m_notes.splitPreview();
    if (!split)
        return;
    const auto x = split->tick * m_scene.pixelsPerTick();
    const auto top = m_scene.viewport.unitToSceneY(127 - split->keyIndex);
    m_scene.canvas->appendSplitIndicator(vertices, x * dpr, top * dpr,
                                         (top + noteHeight * m_scene.verticalScale()) * dpr);
}
