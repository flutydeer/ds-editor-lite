#include "PianoRollCanvasItem.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Views/Common/EditorScrollBars.h"

#include "GhostNoteLayer.h"
#include "GhostNoteSource.h"
#include "NoteAdjacencyUtils.h"
#include "NoteHandleGeometry.h"
#include "NoteEditUtils.h"
#include "NoteErrorToolTipController.h"
#include "NoteLyricPresentation.h"
#include "NoteLyricToolTipController.h"
#include "UI/Controls/PianoPaintUtils.h"
#include "PianoRollCoord.h"
#include "PitchDisplayStrategy.h"
#include "PianoRollUtils.h"
#include "Controller/ClipController.h"
#include "Global/AppGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Utils/AppColorPalette.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include "UI/Views/Common/TimelineLineEmitter.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditController.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditUtils.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/ClipEditor/CurveTransform/CurveTransformSession.h"
#include "UI/Views/ClipEditor/CurveTransform/PitchCurveTransformContext.h"
#include "UI/Views/ClipEditor/CurveRenderUtils.h"
#include "UI/Views/ClipEditor/DrawCurveEditUtils.h"
#include "UI/Utils/OverlappingHandleResolver.h"
#include "UI/Views/Common/AutoPageTurnUtils.h"
#include "UI/Views/Common/EdgeAutoScroller.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorSelectionUtils.h"
#include "UI/Views/Common/EditorResizeUtils.h"
#include "UI/Views/Common/EditorRhiGeometry.h"
#include "UI/Views/Common/EditorGlyphAtlas.h"
#include "UI/Views/Common/EditorStrokeRasterizer.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "UI/Views/Common/QuickInlineTextEdit.h"
#include <lite/Support/ObjectContext.h>
#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorTouchController.h"
#include "UI/Views/Common/EditorViewportController.h"
#include "UI/Views/Common/EditorWheelController.h"
#include "Modules/Inference/EditSessionManager.h"

#include <lite/GUI/Utils/IconUtils.h>
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>
#include <lite/Support/MathUtils.h>
#include <lite/MusicBase/TimelineSnapUtils.h>

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QThread>
#include <QStyleHints>
#include <QContextMenuEvent>
#include <QCursor>
#include <QEvent>
#include <QFontMetricsF>
#include <QHoverEvent>
#include <QQuickWindow>
#include <QKeyEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QSet>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <climits>
#include <numbers>
#include <optional>
#include <utility>

using namespace ClipEditorGlobal;

namespace {
    constexpr float kPitchLineWidth = 1.5f;

    using Vertex = EditorRhiSolidVertex;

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

class PianoRollCanvasItem::Private {
public:
    enum class InlineEditField { None, Lyric, Pronunciation };
    enum class Interaction { None, Move, ResizeLeft, ResizeRight, Draw, RectSelect };

    struct PastePreviewNote {
        int localStart = 0;
        int length = 0;
        int keyIndex = 60;
        QString lyric;
        QString pronunciation;
        bool pronunciationEdited = false;
        bool overlapped = false;
    };

    explicit Private(PianoRollCanvasItem *q)
        : q(q), viewport(nullptr), wheel(&viewport, q, q) {
        viewport.setPixelsPerQuarterNote(pixelsPerQuarterNote);
        viewport.setScaleBounds(0.01, 5.0, 0.5, 8.0);
        viewport.setEnsureContentFillsViewport(true, true);
        viewport.setVerticalContent(128.0, noteHeight);
        ObjectContext::connect(&viewport, &EditorViewportController::viewportChanged, q, [this] {
            hideHoverToolTips();
            this->q->notifyViewportChanged();
            scheduleSnapshot();
        });
        ObjectContext::connect(&edgeAutoScroller, &EdgeAutoScroller::frame, q,
                               [this](const double dtMs) { onEdgeAutoScrollFrame(dtMs); });
        anchorController.setCoordinateMapper({
            [this](const double x) { return qRound(viewport.sceneXToTick(x)); },
            [this](const int tick) { return viewport.tickToSceneX(tick); },
            [this](const double y) { return anchorValueAtSceneY(y); },
            [this](const int value) { return anchorSceneYForValue(value); },
        });
        anchorController.setHostCallbacks({
            [this] { return beginAnchorEditSession(); },
            [this](const QList<AnchorCurve *> &curves) { publishAnchors(curves); },
            [this](const AnchorEditor::EditFinishReason reason) {
                finishAnchorEditSession(reason);
            },
            [this] { scheduleSnapshot(); },
        });
        anchorController.setAlwaysVisible(true);
        ObjectContext::connect(&ghostNotes, &GhostNoteSource::changed, q, [this] {
            ghostLayer.markDirty();
            scheduleSnapshot();
        });
        // A theme switch re-reads every color during the next frame rebuild. Without
        // this the widget keeps blitting the last frame texture with the old palette
        // until the next interaction. The retained ghost layer bakes bar colors, so it
        // must be marked dirty explicitly.
        ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, q, [this] {
            ghostLayer.markDirty();
            scheduleSnapshot();
        });
    }

    ~Private() {
        clearPitchPreview();
    }

    [[nodiscard]] double horizontalScale() const {
        return viewport.horizontalScale();
    }

    [[nodiscard]] double verticalScale() const {
        return viewport.verticalScale();
    }

    [[nodiscard]] double horizontalOffset() const {
        return viewport.horizontalOffset();
    }

    [[nodiscard]] double verticalOffset() const {
        return viewport.verticalOffset();
    }

    void initializeInlineEditor() {
        inlineEditor = new QuickInlineTextEdit(q);
        ObjectContext::connect(inlineEditor, &QuickInlineTextEdit::textSubmitted, q,
                               [this](const QString &text) { submitInlineText(text); });
        ObjectContext::connect(inlineEditor, &QuickInlineTextEdit::navigationRequested, q,
                               [this](const QString &text, const bool backwards) {
                                   navigateInlineText(text, backwards);
                               });
        ObjectContext::connect(inlineEditor, &QuickInlineTextEdit::editCancelled, q,
                               [this] { cancelInlineEdit(); });
    }

    void initializeLyricToolTip() {
        lyricToolTip = std::make_unique<NoteLyricToolTipController>(q);
        errorToolTip = std::make_unique<NoteErrorToolTipController>(q);
    }

    void updateScrollBars() const {
        emit q->scrollMetricsChanged();
    }

    QSizeF scrollContentSize() const {
        return clip ? QSizeF(sceneWidth(), sceneHeight()) : q->size();
    }

    int effectiveSceneLength() const {
        return (clip ? clip->length() : 0) + sceneLengthExtension;
    }

    void setSceneLengthExtension(const int ticks) {
        const auto extension = std::max(0, ticks);
        if (sceneLengthExtension == extension)
            return;
        sceneLengthExtension = extension;
        viewport.setContentTickRange(0.0, effectiveSceneLength());
    }

    void setDataContext(SingingClip *newClip) {
        if (clip == newClip && clip)
            return;
        if (inlineEditor->isEditing())
            inlineEditor->cancel();
        hideHoverToolTips();
        wheel.stop();
        viewport.stopAnimation();
        disarmEdgeAutoScroll();
        noteSelection.clearAnchor();
        discardNoteInteraction();
        finishNoteErase(EditSessionEndReason::Discard);
        cancelPitchEdit();
        cancelPitchTransform();
        pitchTransform.clear();
        pitchTransformContext.clear();
        anchorController.cancel();
        clearSplitPreview();
        clearPastePreview();
        mergedPitchCurveCache.invalidate();
        if (clip)
            QObject::disconnect(clip, nullptr, q, nullptr);

        clip = newClip;
        viewportPositionPending = clip != nullptr;
        pendingCenter.reset();
        pendingScale.reset();
        sceneLengthExtension = 0;
        viewport.setContentTickRange(0.0, effectiveSceneLength());
        if (clip) {
            ObjectContext::connect(clip.data(), &QObject::destroyed, q,
                                   [this] { setDataContext(nullptr); });
            ObjectContext::connect(clip.data(), &SingingClip::noteChanged, q, [this] {
                hideHoverToolTips();
                emit q->accessibleContentChanged();
                if (inlineEditor && inlineEditor->isEditing() &&
                    !clip->findNoteById(inlineEditingNoteId)) {
                    inlineEditor->cancel();
                }
                if (pitchTransformEnabled()) {
                    cancelPitchTransform();
                    pitchTransformContext.invalidate();
                    reloadPitchTransformSource();
                }
                scheduleSnapshot();
            });
            ObjectContext::connect(clip.data(), &SingingClip::paramChanged, q,
                                   [this](const ParamInfo::Name name, Param::Type) {
                                       if (name == ParamInfo::Pitch) {
                                           mergedPitchCurveCache.invalidate();
                                           loadAnchorCurvesFromModel();
                                           if (pitchTransformEnabled() &&
                                               !pitchTransformCommitting) {
                                               cancelPitchTransform();
                                               pitchTransformContext.invalidate();
                                               reloadPitchTransformSource();
                                           }
                                           scheduleSnapshot();
                                       }
                                   });
            ObjectContext::connect(clip.data(), &SingingClip::propertyChanged, q, [this] {
                emit q->accessibleContentChanged();
                viewport.setContentTickRange(0.0, effectiveSceneLength());
                if (pitchTransformEnabled()) {
                    cancelPitchTransform();
                    pitchTransformContext.invalidate();
                    reloadPitchTransformSource();
                }
                q->notifyViewportChanged();
                scheduleSnapshot();
            });
            ObjectContext::connect(clip.data(), &SingingClip::noteInferenceErrorsChanged, q,
                                   [this] {
                                       if (hoveredKey >= 0 && !primaryPointerDown && !pitchEditing() &&
                                           q->presented() &&
                                           !inlineEditor->isEditing())
                                           updateHoverToolTips(lastPointerPosition);
                                       else
                                           hideHoverToolTips();
                                       scheduleSnapshot();
                                   });
        }
        ghostNotes.setHostClip(clip);
        loadAnchorCurvesFromModel();
        anchorController.setEditActive(editMode == EditPitchAnchor);
        reloadPitchTransformSource();
        show();
        updateScrollBars();
        updateAutoPageTurnAvailability();
        emit q->accessibleContentChanged();
        scheduleSnapshot();
    }

    int centeredKeyboardOffset() const {
        return qRound(viewport.maximumOffset(Qt::Vertical) * 0.5);
    }

    void initializeCamera() {
        const auto initialViewport = !cameraInitialized;
        const auto previousOffset = viewport.offset();
        const auto scale = pendingScale.value_or(
            initialViewport ? QPointF(1, 1) : QPointF(horizontalScale(), verticalScale()));
        pendingScale.reset();
        viewport.setScale(scale.x(), scale.y(), {});
        auto targetOffset = viewport.offset();
        targetOffset.setX(0.0);
        if (initialViewport)
            targetOffset.setY(centeredKeyboardOffset());
        if (clip->notes().count() > 0) {
            const auto *firstNote = *clip->notes().begin();
            const auto visibleTicks = q->width() / pixelsPerTick();
            targetOffset.setX(
                qRound((firstNote->localStart() - visibleTicks * 0.3) * pixelsPerTick()));
            const auto noteCenterY = PianoRollCoord::keyIndexToCenterY(
                firstNote->keyIndex(), noteHeight * verticalScale());
            targetOffset.setY(qRound(noteCenterY - q->height() * 0.5));
        }
        cameraInitialized = true;
        if (initialViewport) {
            viewport.setOffset(targetOffset);
            q->notifyViewportChanged();
            return;
        }

        viewport.setOffset({targetOffset.x(), previousOffset.y()});
        viewport.setOffset(targetOffset, true);
    }

    void resize() {
        hideHoverToolTips();
        // The initial split layout can resize an empty clip after its first exposure.
        const bool centered = cameraInitialized && clip && clip->notes().count() == 0 &&
                              viewport.verticalOffset() == centeredKeyboardOffset();
        viewport.setViewportSize(q->size());
        if (centered)
            viewport.setOffset({viewport.horizontalOffset(), qreal(centeredKeyboardOffset())});
        show();
    }

    void show() {
        if (viewportPositionPending && clip && q->presented() && !q->size().isEmpty()) {
            viewportPositionPending = false;
            initializeCamera();
            if (pendingCenter) {
                const auto center = *pendingCenter;
                pendingCenter.reset();
                viewport.centerAt(center.x() - clip->start(),
                                  PianoRollCoord::keyIndexToCenterY(center.y(), 1.0));
            }
            updateScrollBars();
            scheduleSnapshot();
        }
    }

    void setTrackColorIndex(const int index) {
        trackColorIndex = index;
        scheduleSnapshot();
    }

    double startTick() const {
        return (clip ? clip->start() : 0) + viewport.startTick();
    }

    double endTick() const {
        return (clip ? clip->start() : 0) + viewport.endTick();
    }

    double topKeyIndex() const {
        return 127.0 - viewport.topUnit();
    }

    double bottomKeyIndex() const {
        return 127.0 - viewport.bottomUnit();
    }

    double centerKeyIndex() const {
        return PianoRollCoord::centerYToKeyIndex(viewport.state().centerUnit, 1.0);
    }

    bool centerAt(const double tick, const double keyIndex) {
        if (!clip || !std::isfinite(tick) || !std::isfinite(keyIndex))
            return false;
        wheel.stop();
        show();
        if (viewportPositionPending) {
            pendingCenter = QPointF(tick, keyIndex);
            return true;
        }
        return viewport.centerAt(tick - clip->start(),
                                 PianoRollCoord::keyIndexToCenterY(keyIndex, 1.0));
    }

    bool setViewScale(const double horizontal, const double vertical) {
        if (!std::isfinite(horizontal) || !std::isfinite(vertical) || horizontal <= 0.0 ||
            vertical <= 0.0)
            return false;
        wheel.stop();
        show();
        if (viewportPositionPending) {
            pendingScale = QPointF(horizontal, vertical);
            return true;
        }
        return viewport.setScale(horizontal, vertical,
                                 QPointF(q->width() * 0.5, q->height() * 0.5));
    }

    int horizontalBarValue() const {
        return qRound(horizontalOffset());
    }

    void setHorizontalBarValue(const int value) {
        wheel.stop();
        viewport.setOffset({static_cast<double>(value), verticalOffset()});
    }

    void setPlaybackPosition(const double tick) {
        playbackPosition = tick;
        handleAutoPageTurn();
        q->requestFrame();
    }

    void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const {
        if (clip && q->width() > 0 && q->height() > 0) {
            const auto currentX = viewport.tickToSceneX(playbackPosition - clip->start());
            q->appendPlayhead(rects, currentX - horizontalOffset(), q->playPosIndicatorColor());
        }
    }

    void setAutoPageTurn(const bool enabled) {
        autoPageTurn = enabled;
        if (enabled)
            handleAutoPageTurn(true);
    }

    void handleAutoPageTurn(const bool justEnabled = false) {
        const auto &anchorState = anchorController.state();
        if (!autoPageTurn || !autoPageTurnAvailable || !clip || edgeAutoScroller.isRunning() ||
            appStatus->currentEditObject != AppStatus::EditObjectType::None ||
            interaction != Interaction::None || pitchEditing() || anchorState.dragging ||
            anchorState.selecting) {
            return;
        }

        if (const auto page = AutoPageTurnUtils::nextPageStart(startTick(), endTick(),
                                                               playbackPosition, justEnabled)) {
            wheel.stop();
            viewport.setStartTick(*page - clip->start());
        }
    }

    void updateAutoPageTurnAvailability() {
        const auto available = clip && AutoPageTurnUtils::isPageDurationAvailable(
                                           appModel->timeline(), startTick(), endTick());
        if (autoPageTurnAvailable != available) {
            autoPageTurnAvailable = available;
            emit q->autoPageTurnAvailabilityChanged(available);
        }
    }

    HistoryFocusVisibility focusVisibility(const HistoryFocus &focus) const {
        if (!clip || focus.kind != HistoryFocusKind::PianoRollNotes || !focus.isValid())
            return HistoryFocusVisibility::Unavailable;
        if (focus.containerId >= 0 && focus.containerId != clip->id())
            return HistoryFocusVisibility::ContextSwitchRequired;
        QList<int> resolvedIds;
        const auto bounds = focusSceneRect(focus, &resolvedIds);
        if (!resolvedIds.isEmpty()) {
            return viewport.logicalVisibleSceneRect().contains(bounds)
                       ? HistoryFocusVisibility::Visible
                       : HistoryFocusVisibility::ScrollRequired;
        }
        const auto tickOffset = focus.ticksAreLocal ? clip->start() : 0.0;
        const auto logical = viewport.logicalVisibleSceneRect();
        const auto visibleStartTick = clip->start() + viewport.sceneXToTick(logical.left());
        const auto visibleEndTick = clip->start() + viewport.sceneXToTick(logical.right());
        const auto tickVisible = focus.tickStart + tickOffset >= visibleStartTick &&
                                 focus.tickEnd + tickOffset <= visibleEndTick;
        const auto topKey = 127.0 - viewport.sceneYToUnit(logical.top());
        const auto bottomKey = 127.0 - viewport.sceneYToUnit(logical.bottom());
        const auto keyVisible = focus.valueStart >= bottomKey && focus.valueEnd <= topKey;
        return tickVisible && keyVisible ? HistoryFocusVisibility::Visible
                                         : HistoryFocusVisibility::ScrollRequired;
    }

    bool revealFocus(const HistoryFocus &focus, const bool animated) {
        if (focusVisibility(focus) == HistoryFocusVisibility::Unavailable || !clip)
            return false;
        if (focus.containerId >= 0 && focus.containerId != clip->id())
            return false;
        wheel.stop();
        auto bounds = focusSceneRect(focus);
        if (!bounds.isValid() || bounds.isNull())
            return false;
        constexpr double margin = 24.0;
        const auto viewportSize = viewport.viewportSize();
        const auto availableWidth = std::max(1.0, viewportSize.width() - margin * 2.0);
        const auto availableHeight = std::max(1.0, viewportSize.height() - margin * 2.0);
        auto targetScaleX = horizontalScale();
        auto targetScaleY = verticalScale();
        if (bounds.width() > availableWidth)
            targetScaleX *= availableWidth / bounds.width();
        if (bounds.height() > availableHeight)
            targetScaleY *= availableHeight / bounds.height();
        targetScaleX = viewport.boundedScale(Qt::Horizontal, targetScaleX);
        targetScaleY = viewport.boundedScale(Qt::Vertical, targetScaleY);
        if (!viewport.setScale(targetScaleX, targetScaleY,
                               QPointF(viewportSize.width() * 0.5, viewportSize.height() * 0.5))) {
            return false;
        }
        bounds = focusSceneRect(focus);
        if (!ensureSceneRectVisible(bounds, margin, margin, animated))
            return false;
        return viewport.logicalVisibleSceneRect().contains(bounds);
    }

    void horizontalScale(QWheelEvent *event) {
        if (!clip)
            return;
        wheel.horizontalScale(event);
    }

    void verticalScale(QWheelEvent *event) {
        if (!clip)
            return;
        wheel.verticalScale(event);
    }

    void horizontalScroll(QWheelEvent *event) {
        wheel.horizontalScroll(event);
    }

    void verticalScroll(QWheelEvent *event) {
        wheel.verticalScroll(event);
    }

    QPointF scenePositionAt(const QPointF &viewportPosition) const {
        return viewport.viewportToScene(viewportPosition);
    }

    Qt::Orientations edgeAutoScrollAxes() const {
        if (noteErasing || anchorController.edgeAutoScrollAxes() ||
            interaction == Interaction::Move ||
            (interaction == Interaction::RectSelect && editMode != IntervalSelect)) {
            return Qt::Horizontal | Qt::Vertical;
        }
        if (interaction == Interaction::ResizeLeft || interaction == Interaction::ResizeRight ||
            interaction == Interaction::Draw ||
            (interaction == Interaction::RectSelect && editMode == IntervalSelect)) {
            return Qt::Horizontal;
        }
        return {};
    }

    void prepareEdgeAutoScroll(const QPointF &pressPosition) {
        edgeAutoScroller.prepareDrag(pressPosition);
    }

    void disarmEdgeAutoScroll() {
        edgeAutoScroller.stopDrag();
    }

    void updateEdgeAutoScrollState(const QPointF &pointerPosition) {
        const auto axes = edgeAutoScrollAxes();
        if (!axes) {
            disarmEdgeAutoScroll();
            return;
        }

        const QRectF viewportRect(QPointF(), q->size());
        edgeAutoScroller.setDragAxes(axes);
        edgeAutoScroller.updateDragState(pointerPosition, viewportRect,
                                         QGuiApplication::styleHints()->startDragDistance());
    }

    void continueEdgeDragAt(const QPointF &viewportPosition,
                            const Qt::KeyboardModifiers modifiers) {
        if (editMode == EditPitchAnchor) {
            anchorController.continueDragAtScene(scenePositionAt(viewportPosition));
            return;
        }
        if (noteErasing) {
            eraseNoteAt(viewportPosition);
            return;
        }
        if (interaction == Interaction::Draw) {
            updateDrawNote(viewportPosition);
        } else if (interaction == Interaction::RectSelect) {
            updateRubberBandSelection(viewportPosition);
        } else if (interaction != Interaction::None) {
            updateInteractionDelta(viewportPosition, modifiers);
            scheduleSnapshot();
        }
    }

    void onEdgeAutoScrollFrame(const double dtMs) {
        if (!edgeAutoScroller.isDragArmed() || !EditorPointer::isPointerPressed() ||
            !q->presented()) {
            disarmEdgeAutoScroll();
            return;
        }

        const auto pointerPosition = lastPointerPosition;
        const QRectF viewportRect(QPointF(), q->size());
        const auto step = edgeAutoScroller.computeDragStep(pointerPosition, viewportRect, dtMs);
        if (step.x() > 0 &&
            (interaction == Interaction::Move || interaction == Interaction::ResizeRight ||
             interaction == Interaction::Draw)) {
            const auto maximumOffset =
                std::max(0.0, viewport.tickToSceneX(effectiveSceneLength()) - q->width());
            if (viewport.horizontalOffset() >= maximumOffset - 1.0) {
                const auto visibleTicks = std::max(1, qRound(endTick() - startTick()));
                setSceneLengthExtension(sceneLengthExtension + visibleTicks);
            }
        }
        if (!step.isNull())
            viewport.scrollBy(step);
        continueEdgeDragAt(EdgeAutoScroller::clampToRect(pointerPosition, viewportRect),
                           dragModifiers);
        updateEdgeAutoScrollState(pointerPosition);
    }

    int keyAt(const QPointF &viewportPosition) const {
        const auto row = static_cast<int>(
            std::floor(viewport.sceneYToUnit(viewport.viewportToScene(viewportPosition).y())));
        return std::clamp(127 - row, 0, 127);
    }

    double localTickAt(const QPointF &viewportPosition) const {
        return viewport.sceneXToTick(viewport.viewportToScene(viewportPosition).x());
    }

    Note *noteAt(const QPointF &viewportPosition) const {
        if (!clip)
            return nullptr;
        // A finger has no hover cursor; the grab target can only be explained by
        // the drawn ring. The left/right bands hang outside the note's edge where
        // the body scan cannot find them, so under the affordance the band comes
        // first in the hit order: once a neighbouring note covers the band, the
        // body scan always hits the unselected neighbour first and a trailing
        // fallback never gets its turn, degrading the handle into canvas panning.
        // The band participates in hit testing only while the affordance is active
        // (framedNote()'s visibility contract), so mouse and pen hits stay
        // point-for-point identical to before; a neighbour under the band is picked
        // via its own body outside the band instead.
        if (auto *framed = framedNote(); framed &&
            NoteHandleGeometry::sideBandContains(noteViewportRect(framed), viewportPosition))
            return framed;
        const auto tick = localTickAt(viewportPosition);
        const auto key = keyAt(viewportPosition);
        for (auto iterator = clip->notes().rbegin(); iterator != clip->notes().rend(); ++iterator) {
            auto *note = *iterator;
            if (erasedNoteIds.contains(note->id()))
                continue;
            if (note->keyIndex() == key && tick >= note->localStart() &&
                tick <= note->localStart() + note->length())
                return note;
        }
        return nullptr;
    }

    // The frame's visibility contract shares one policy with Legacy
    // (NoteHandleGeometry::frameVisible)
    bool noteHandleFrameVisible(bool touch = EditorPointer::touchAffordanceActive()) const {
        if (!clip)
            return false;
        const auto selected = appStatus->selectedNotes.get();
        const auto inlineEditing = inlineEditField != InlineEditField::None &&
                                   selected.size() == 1 && selected.first() == inlineEditingNoteId;
        return NoteHandleGeometry::frameVisible(touch, selected.size(), editMode, inlineEditing);
    }

    Note *framedNote(bool touch = EditorPointer::touchAffordanceActive()) const {
        const auto id = framedNoteId(touch);
        return id >= 0 ? clip->findNoteById(id) : nullptr;
    }

    // Nothing else asks for a repaint when the precise pointer clears the touch
    // affordance, so schedule the snapshot here on demand
    void syncNoteHandleFrame() {
        if (noteHandleFrameShown != noteHandleFrameVisible())
            scheduleSnapshot();
    }

    QList<int> orderedNoteIds() const {
        QList<int> result;
        if (clip) {
            result.reserve(clip->notes().count());
            for (const auto *note : clip->notes())
                result.append(note->id());
        }
        return result;
    }

    void syncNoteSelection(const QList<int> &selection) {
        noteSelection.synchronize(selection);
        if (appStatus->selectedNotes.get() != selection)
            clipController->selectNotes(selection, true);
    }

    bool noteEditingEnabled() const {
        return editMode == Select || editMode == IntervalSelect || editMode == DrawNote;
    }

    Interaction noteInteractionAt(const Note *note, const QPointF &viewportPosition) const {
        if (!note)
            return Interaction::None;
        const auto rect = noteViewportRect(note);
        // For the note wearing the handles, the grab zone also includes the handle
        // width beyond the left/right edges
        const auto framesActive = note->id() == framedNoteId();
        const auto edge = NoteHandleGeometry::resizeEdgeAt(viewportPosition, rect,
                                                          EditorPointer::resizeTolerance(),
                                                          framesActive);
        if (edge == EditorResizeUtils::HorizontalEdge::Left)
            return Interaction::ResizeLeft;
        if (edge == EditorResizeUtils::HorizontalEdge::Right)
            return Interaction::ResizeRight;
        return Interaction::Move;
    }

    static EditorResizeUtils::HorizontalEdge
        horizontalEdgeOf(const Interaction interaction) {
        return interaction == Interaction::ResizeLeft
                   ? EditorResizeUtils::HorizontalEdge::Left
               : interaction == Interaction::ResizeRight
                   ? EditorResizeUtils::HorizontalEdge::Right
                   : EditorResizeUtils::HorizontalEdge::None;
    }

    // The frame's target note id, -1 for none. One read-only policy serves both
    // drawing and hit testing
    int framedNoteId(bool touch = EditorPointer::touchAffordanceActive()) const {
        if (!noteHandleFrameVisible(touch))
            return -1;
        const auto selected = appStatus->selectedNotes.get();
        return selected.size() == 1 ? selected.first() : -1;
    }

    // The erase action of the pen stroke in flight, or Unsupported when no pen
    // erase stroke is running. The intent is process wide, so the armed tool
    // has to answer for itself: only a tool that can erase sees anything.
    [[nodiscard]] EditorPenEraser penEraseIntent() const {
        if (!EditorPointer::isPenEraseIntentActive())
            return EditorPenEraser::Unsupported;
        return q->penEraserAction();
    }

    void updateNoteCursor(const QPointF &viewportPosition, const Qt::KeyboardModifiers modifiers) {
        // The pen eraser outranks the tool's own cursor while it is in range and
        // this tool has something it could erase. This is the view's half of the
        // hover hint: EditorPenController re-applies the same cursor when the
        // pen changes state without moving (a barrel press mid-hover), but a
        // hover move arrives here and would otherwise put the tool cursor back.
        if (EditorPenController::eraseHintFor(q->penEraserAction())) {
            q->setCursor(EditorPenController::eraseCursor());
            return;
        }
        // The pen is offering an eraser this tool has no use for, so the stroke
        // will be swallowed whole (see EditorPenPolicy). A cursor that promises
        // the tool's own action would be a lie: there is nothing it can do.
        if (EditorPenController::eraseHintRefused(q->penEraserAction())) {
            q->setCursor(Qt::ForbiddenCursor);
            return;
        }
        if (pitchTransformEnabled()) {
            updatePitchTransformCursor(viewportPosition);
            return;
        }
        if (!noteEditingEnabled()) {
            q->setCursor(Qt::ArrowCursor);
            return;
        }
        const auto *note = noteAt(viewportPosition);
        const auto interaction = noteInteractionAt(note, viewportPosition);
        const auto resizing =
            interaction == Interaction::ResizeLeft || interaction == Interaction::ResizeRight;
        // Shift offers the joint boundary drag; a neighbor that does not share the
        // boundary (gap or overlap) cannot follow it, so the cursor refuses instead
        // of letting the drag pull one note away from the other
        if (resizing && modifiers.testFlag(Qt::ShiftModifier)) {
            const auto neighbor =
                NoteAdjacencyUtils::neighborForEdge(clip, note, horizontalEdgeOf(interaction));
            if (neighbor.neighbor && !neighbor.exactlyAdjacent) {
                q->setCursor(Qt::ForbiddenCursor);
                return;
            }
        }
        q->setCursor(resizing ? Qt::SizeHorCursor : Qt::ArrowCursor);
    }

    QFont lyricFont() const {
        QFont font;
        font.setPixelSize(std::max(1, q->noteFontPixelSize()));
        return font;
    }

    // The error badge sits outside its note, so it cannot be reached through
    // noteAt; hit-test the badge rects of the errored notes directly
    const Note *errorBadgeAt(const QPointF &viewportPosition) const {
        if (!clip)
            return nullptr;
        const auto &errors = clip->noteInferenceErrors();
        if (errors.isEmpty())
            return nullptr;
        for (auto iterator = clip->notes().rbegin(); iterator != clip->notes().rend(); ++iterator) {
            const auto *note = *iterator;
            if (erasedNoteIds.contains(note->id()) || !errors.contains(note->id()))
                continue;
            if (PianoRollUtils::noteErrorBadgeRect(noteViewportRect(note))
                    .contains(viewportPosition))
                return note;
        }
        return nullptr;
    }

    void updateHoverToolTips(const QPointF &viewportPosition) {
        if (!clip) {
            hideHoverToolTips();
            return;
        }

        // The error badge outranks the elided-lyric tooltip: a pointer resting
        // on the badge asks why the note is silent
        if (const auto *badgeNote = errorBadgeAt(viewportPosition)) {
            lyricToolTip->hide();
            showErrorToolTip(badgeNote->id(),
                             clip->noteInferenceErrors().value(badgeNote->id()),
                             noteViewportRect(badgeNote), true);
            return;
        }
        if (errorToolTip)
            errorToolTip->hide();

        auto *note = noteAt(viewportPosition);
        const bool editing = inlineEditor && inlineEditor->isEditing();
        if (!note || editing) {
            hideHoverToolTips();
            return;
        }

        const auto noteRect = noteViewportRect(note);
        const QRectF visibleRect(QPointF(), QSizeF(q->size()));
        const auto font = lyricFont();
        const auto layout = NoteLyricPresentation::layout(
            EditorItemGeometry::noteItemBounds(noteRect), note->lyric(), font, horizontalScale());
        if (!NoteLyricPresentation::isElidedInRect(layout, note->lyric(), font, visibleRect)) {
            hideHoverToolTips();
            return;
        }

        const auto visibleNoteRect = noteRect.intersected(visibleRect).toAlignedRect();
        lyricToolTip->showFor(
            note->id(), note->lyric(),
            {q->mapToGlobal(visibleNoteRect.topLeft()).toPoint(), visibleNoteRect.size()});
    }

    void showErrorToolTip(const int noteId, const NoteInferenceErrorInfo &error,
                          const QRectF &noteRect, const bool delayed = false) {
        // Anchor the card on the badge the pointer rests on, not on the note:
        // the note's visible rect drifts with zoom and viewport clipping, and
        // the card gap would land right on the badge, which hangs above the
        // note's top edge
        const QRectF visibleRect(QPointF(), QSizeF(q->size()));
        const auto badgeRect =
            PianoRollUtils::noteErrorBadgeRect(noteRect)
                .intersected(visibleRect)
                .toAlignedRect();
        // The task detail replaces the generic body when present: repeating the
        // generic explanation next to its specific cause is just noise
        auto message = error.detail.isEmpty()
                           ? PianoRollUtils::noteInferenceErrorText(error)
                           : error.detail;
        const QRect screenAnchor = {q->mapToGlobal(badgeRect.topLeft()).toPoint(),
                                    badgeRect.size()};
        if (delayed)
            errorToolTip->hoverFor(noteId,
                                   PianoRollUtils::noteInferenceErrorTitle(error.reason),
                                   message, screenAnchor);
        else
            errorToolTip->showFor(noteId,
                                  PianoRollUtils::noteInferenceErrorTitle(error.reason),
                                  message, screenAnchor);
    }

    void hideHoverToolTips() {
        if (lyricToolTip)
            lyricToolTip->hide();
        if (errorToolTip)
            errorToolTip->hide();
    }

    void eraseNoteAt(const QPointF &viewportPosition) {
        auto *note = noteAt(viewportPosition);
        if (!note || erasedNoteIds.contains(note->id()))
            return;
        if (noteEraseSessionId == 0 && !editSessionManager->hasActiveTransaction()) {
            noteEraseSessionId = editSessionManager->beginTransaction(
                AppStatus::EditObjectType::Note, clip ? clip->id() : -1, {}, {}, {}, {}, true);
        }
        appStatus->currentEditObject = AppStatus::EditObjectType::Note;
        erasedNoteIds.append(note->id());
        appStatus->pianoRollNoteErasePreview = erasedNoteIds;
        editSessionManager->addNoteIds({note->id()});
        scheduleSnapshot();
    }

    void finishNoteErase(const EditSessionEndReason reason) {
        if (!noteErasing && erasedNoteIds.isEmpty() && noteEraseSessionId == 0)
            return;
        if (reason == EditSessionEndReason::Commit && !erasedNoteIds.isEmpty())
            clipController->onRemoveNotes(erasedNoteIds);
        appStatus->pianoRollNoteErasePreview = {};
        erasedNoteIds.clear();
        noteErasing = false;
        if (noteEraseSessionId != 0 && editSessionManager->hasActiveTransaction() &&
            editSessionManager->activeSession().sessionId == noteEraseSessionId) {
            editSessionManager->endTransaction(noteEraseSessionId, reason);
        }
        noteEraseSessionId = 0;
        if (!editSessionManager->hasActiveTransaction())
            appStatus->currentEditObject = AppStatus::EditObjectType::None;
        scheduleSnapshot();
    }

    void clearSplitPreview() {
        if (splitPreviewNoteId < 0)
            return;
        splitPreviewNoteId = -1;
        splitPreviewTick = 0;
        scheduleSnapshot();
    }

    void updateSplitPreview(const QPointF &viewportPosition) {
        if (!clip || editMode != SplitNote) {
            clearSplitPreview();
            return;
        }

        auto *note = noteAt(viewportPosition);
        if (!note) {
            clearSplitPreview();
            return;
        }

        const auto quantizedTickLength = TimelineSnapUtils::quantizeStep(
            appStatus->pianoRollQuantize, !appStatus->pianoRollQuantizeEnabled);
        const auto globalTick = localTickAt(viewportPosition) + clip->start();
        const auto snappedGlobalTick =
            TimelineSnapUtils::snapNearest(globalTick, quantizedTickLength, appModel->timeline());
        const auto snappedLocalTick = snappedGlobalTick - clip->start();
        const auto noteEnd = note->localStart() + note->length();
        if (snappedLocalTick <= note->localStart() || snappedLocalTick >= noteEnd) {
            clearSplitPreview();
            return;
        }

        if (splitPreviewNoteId == note->id() && splitPreviewTick == snappedLocalTick)
            return;
        splitPreviewNoteId = note->id();
        splitPreviewTick = snappedLocalTick;
        scheduleSnapshot();
    }

    void showSplitPreview(const int noteId, const int globalTick) {
        if (!clip) {
            clearSplitPreview();
            return;
        }
        const auto pos = PianoRollUtils::splitPreviewPosition(
            clip, clip->findNoteById(noteId), globalTick);
        if (!pos.valid) {
            clearSplitPreview();
            return;
        }
        if (splitPreviewNoteId == noteId && splitPreviewTick == pos.localSplitPos)
            return;
        splitPreviewNoteId = noteId;
        splitPreviewTick = pos.localSplitPos;
        scheduleSnapshot();
    }

    void setPastePreview(const PianoRollPastePreviewData &data, const int globalTick) {
        pastePreviewNotes.clear();
        if (!clip || data.notes.isEmpty()) {
            scheduleSnapshot();
            return;
        }

        const auto localPreviewStart = globalTick - clip->start();
        pastePreviewNotes.reserve(data.notes.size());
        for (const auto &note : data.notes)
            pastePreviewNotes.append({note.relativeStart + localPreviewStart, note.length, note.key,
                                      note.lyric, note.pronunciation, note.pronunciationEdited,
                                      note.overlapped});
        scheduleSnapshot();
    }

    void clearPastePreview() {
        if (pastePreviewNotes.isEmpty())
            return;
        pastePreviewNotes.clear();
        scheduleSnapshot();
    }

    QRectF noteViewportRect(const Note *note) const {
        if (!note)
            return {};
        return noteSceneRect(note).translated(-viewport.offset());
    }

    static QRectF pronunciationBounds(const QRectF &modelRect) {
        const auto noteBounds = EditorItemGeometry::noteItemBounds(modelRect);
        return EditorItemGeometry::noteItemBounds(
            {modelRect.x(), modelRect.y() + noteBounds.height(), noteBounds.width(), 20.0});
    }

    Note *pronunciationAt(const QPointF &viewportPosition) const {
        if (!clip)
            return nullptr;
        for (auto iterator = clip->notes().rbegin(); iterator != clip->notes().rend(); ++iterator) {
            auto *note = *iterator;
            if (pronunciationBounds(noteViewportRect(note)).contains(viewportPosition) &&
                !note->pronunciation().result().isEmpty()) {
                return note;
            }
        }
        return nullptr;
    }

    Note *noteForSelectionAt(const QPointF &viewportPosition) const {
        if (auto *note = noteAt(viewportPosition))
            return note;
        return pronunciationAt(viewportPosition);
    }

    struct NoteContextTarget {
        Note *note = nullptr;
        bool pronunciation = false;
    };

    NoteContextTarget noteContextTargetAt(const QPointF &viewportPosition) const {
        if (auto *note = pronunciationAt(viewportPosition))
            return {note, true};
        return {noteAt(viewportPosition), false};
    }

    QRect inlineAnchorRect(const QRectF &bounds) const {
        const auto viewportRect = q->boundingRect().toAlignedRect();
        // The field includes both rounded endpoints of the note or pronunciation outline.
        QRect anchorRect(bounds.topLeft().toPoint(), bounds.bottomRight().toPoint());
        const int width = std::min(viewportRect.width(), std::max(40, anchorRect.width()));
        const int height = std::min(viewportRect.height(), std::max(20, anchorRect.height()));
        anchorRect.setSize({width, height});
        anchorRect.moveLeft(std::clamp(anchorRect.left(), 0, viewportRect.width() - width));
        anchorRect.moveTop(std::clamp(anchorRect.top(), 0, viewportRect.height() - height));
        return anchorRect;
    }

    QuickInlineTextEdit::Style inlineStyle(const QString &label) const {
        const auto *theme = ThemeManager::instance();
        QuickInlineTextEdit::Style style;
        style.foreground = theme->semanticColor(QStringLiteral("control.foreground.default"));
        const auto fill = theme->colorType() == ThemeManager::ThemeColorType::Light
                              ? QStringLiteral("surface.sunken")
                              : QStringLiteral("surface.input");
        style.background = theme->semanticColor(fill);
        style.underline = theme->semanticColor(QStringLiteral("border.focus"));
        style.selection = theme->semanticColor(QStringLiteral("selection.textFill"));
        style.selectedText = theme->semanticColor(QStringLiteral("selection.text"));
        style.horizontalPadding = 2;
        style.fullBorder = true;
        style.accessibleName = label;
        return style;
    }

    void startLyricEdit(Note *note) {
        if (!note || !inlineEditor)
            return;
        if (inlineEditField == InlineEditField::Lyric && inlineEditingNoteId == note->id() &&
            inlineEditor->isEditing()) {
            return;
        }
        hideHoverToolTips();
        finishInlineEditing();
        inlineEditField = InlineEditField::Lyric;
        inlineEditingNoteId = note->id();
        QFont font = q->canvasFont();
        font.setPixelSize(q->noteFontPixelSize());
        const auto bounds = EditorItemGeometry::noteItemBounds(noteViewportRect(note));
        if (!inlineEditor->showAt(inlineAnchorRect(bounds), note->lyric(), font,
                                  inlineStyle(PianoRollCanvasItem::tr("Lyric")), true))
            cancelInlineEdit();

        scheduleSnapshot();
    }

    void startPronunciationEdit(Note *note) {
        if (!note || !inlineEditor)
            return;
        if (inlineEditField == InlineEditField::Pronunciation &&
            inlineEditingNoteId == note->id() && inlineEditor->isEditing()) {
            return;
        }
        hideHoverToolTips();
        finishInlineEditing();
        inlineEditField = InlineEditField::Pronunciation;
        inlineEditingNoteId = note->id();
        const auto pronunciationRect = pronunciationBounds(noteViewportRect(note));
        QFont font = q->canvasFont();
        font.setPixelSize(q->noteFontPixelSize());
        const auto pronunciation = note->pronunciation();
        const auto text = pronunciation.isEdited() ? pronunciation.edited : pronunciation.original;
        if (!inlineEditor->showAt(inlineAnchorRect(pronunciationRect), text, font,
                                  inlineStyle(PianoRollCanvasItem::tr("Pronunciation"))))
            cancelInlineEdit();

        scheduleSnapshot();
    }

    void finishInlineEditing() {
        if (inlineEditor && inlineEditor->isEditing())
            inlineEditor->submit();
    }

    void cancelInlineEdit() {
        inlineEditField = InlineEditField::None;
        inlineEditingNoteId = -1;
        scheduleSnapshot();
    }

    void submitInlineText(const QString &text) {
        const auto field = inlineEditField;
        const auto noteId = inlineEditingNoteId;
        cancelInlineEdit();
        if (!clip)
            return;
        const auto *note = clip->findNoteById(noteId);
        if (!note)
            return;
        if (field == InlineEditField::Lyric) {
            auto lyric = text.trimmed();
            if (lyric.isEmpty())
                lyric = appOptions->general()->defaultLyricForLanguage(note->language());
            if (lyric != note->lyric())
                clipController->onNoteLyricEdited(noteId, lyric);
        } else if (field == InlineEditField::Pronunciation) {
            const auto pronunciation = note->pronunciation();
            const auto displayText =
                pronunciation.isEdited() ? pronunciation.edited : pronunciation.original;
            const auto editedText = text.trimmed();
            if (editedText != displayText && editedText != pronunciation.edited)
                clipController->onNotePronunciationEdited(noteId, editedText);
        }
    }

    void navigateInlineText(const QString &text, const bool backwards) {
        const auto currentId = inlineEditingNoteId;
        submitInlineText(text);
        if (!clip)
            return;
        const auto ordered = clip->notes().toList();
        const auto current =
            std::find_if(ordered.begin(), ordered.end(),
                         [currentId](const Note *note) { return note->id() == currentId; });
        if (current == ordered.end())
            return;
        const auto index = static_cast<qsizetype>(std::distance(ordered.begin(), current));
        const auto target = backwards ? index - 1 : index + 1;
        if (target < 0 || target >= ordered.size())
            return;
        clipController->selectNotes({ordered.at(target)->id()}, true);
        startLyricEdit(ordered.at(target));
    }

    QPoint pitchPointAt(const QPointF &viewportPosition) const {
        const auto tick = std::max(
            0, MathUtils::round(static_cast<int>(localTickAt(viewportPosition)), DrawCurve().step));
        const auto sceneY = viewport.viewportToScene(viewportPosition).y();
        const auto value = qRound((127.5 - viewport.sceneYToUnit(sceneY)) * 100.0);
        return {tick, std::clamp(value, 0, 12700)};
    }

    void clearPitchPreview() {
        qDeleteAll(pitchPreviewCurves);
        pitchPreviewCurves.clear();
        pitchDrawStroke = {};
        pitchTraceSource.clear();
        mergedPitchCurveCache.invalidate();
    }

    [[nodiscard]] bool pitchTransformEnabled() const {
        return editMode == ModulatePitch;
    }

    [[nodiscard]] bool pitchTransformActive() const {
        return pitchTransform.phase() != CurveTransform::Phase::Idle;
    }

    [[nodiscard]] double pitchTransformViewportX(const int tick) const {
        return viewport.tickToSceneX(tick) - horizontalOffset();
    }

    [[nodiscard]] QRectF pitchTransformFactorHandleRect() const {
        const auto &bounds = pitchTransform.bounds();
        constexpr double width = 54.0;
        constexpr double height = 24.0;
        const auto center =
            (pitchTransformViewportX(bounds.a) + pitchTransformViewportX(bounds.b)) * 0.5;
        return {center - width * 0.5, 8.0, width, height};
    }

    [[nodiscard]] QVector<double> pitchTransformBoundaryPositions() const {
        const auto &bounds = pitchTransform.bounds();
        return {pitchTransformViewportX(bounds.c), pitchTransformViewportX(bounds.a),
                pitchTransformViewportX(bounds.b), pitchTransformViewportX(bounds.d)};
    }

    [[nodiscard]] int pitchTransformBoundaryIndexAt(const double viewportX) const {
        if (pitchTransform.phase() != CurveTransform::Phase::Adjusting ||
            !pitchTransform.bounds().isValid()) {
            return -1;
        }
        const auto positions = pitchTransformBoundaryPositions();
        constexpr double hitRadius = 5.0;
        int nearestIndex = -1;
        double nearestDistance = hitRadius + 1.0;
        for (int i = 0; i < positions.size(); ++i) {
            const auto distance = std::abs(viewportX - positions.at(i));
            if (distance <= hitRadius && distance < nearestDistance) {
                nearestIndex = i;
                nearestDistance = distance;
            }
        }
        return nearestIndex;
    }

    [[nodiscard]] bool pitchTransformVerticalDragAreaContains(
        const QPointF &viewportPosition) const {
        if (pitchTransform.phase() != CurveTransform::Phase::Adjusting ||
            !pitchTransform.bounds().isValid()) {
            return false;
        }
        if (pitchTransformFactorHandleRect().contains(viewportPosition))
            return true;
        const auto &bounds = pitchTransform.bounds();
        const auto left = pitchTransformViewportX(bounds.a);
        const auto right = pitchTransformViewportX(bounds.b);
        return QRectF(QPointF(left, 0.0), QPointF(right, q->height()))
            .normalized()
            .contains(viewportPosition);
    }

    void updatePitchTransformCursor(const QPointF &viewportPosition) {
        if (!pitchTransformEnabled() || pitchTransform.phase() == CurveTransform::Phase::Idle ||
            pitchTransform.phase() == CurveTransform::Phase::Selecting) {
            setPitchTransformHover(-1);
            q->setCursor(Qt::ArrowCursor);
            return;
        }
        if (pitchTransform.phase() == CurveTransform::Phase::Transforming) {
            setPitchTransformHover(-1);
            q->setCursor(Qt::SizeVerCursor);
            return;
        }
        if (pitchTransformFactorHandleRect().contains(viewportPosition)) {
            setPitchTransformHover(-1);
            q->setCursor(Qt::SizeVerCursor);
            return;
        }
        const auto boundaryIndex = pitchTransformBoundaryIndexAt(viewportPosition.x());
        if (pitchTransformBoundaryDragging || boundaryIndex >= 0) {
            setPitchTransformHover(boundaryIndex);
            q->setCursor(Qt::SizeHorCursor);
            return;
        }
        setPitchTransformHover(-1);
        q->setCursor(pitchTransformVerticalDragAreaContains(viewportPosition) ? Qt::SizeVerCursor
                                                                             : Qt::ArrowCursor);
    }

    void setPitchTransformHover(const int boundaryIndex) {
        if (pitchTransformHoveredBoundary == boundaryIndex)
            return;
        pitchTransformHoveredBoundary = boundaryIndex;
        scheduleSnapshot();
    }

    [[nodiscard]] static CurveTransform::Boundary pitchTransformBoundaryAt(const int index) {
        switch (index) {
            case 0:
                return CurveTransform::Boundary::C;
            case 1:
                return CurveTransform::Boundary::A;
            case 2:
                return CurveTransform::Boundary::B;
            case 3:
                return CurveTransform::Boundary::D;
            default:
                return CurveTransform::Boundary::None;
        }
    }

    void resetPitchTransformDrag() {
        pitchTransform.endBoundaryDrag();
        pitchTransformBoundaryDragging = false;
        pitchTransformBoundaryResolved = false;
        pitchTransformBoundaryInitialIndex = -1;
        pitchTransformBoundary = CurveTransform::Boundary::None;
        pitchTransformMouseDown = false;
        setPitchTransformHover(-1);
    }

    void reloadPitchTransformSource() {
        if (!clip || !pitchTransformEnabled()) {
            pitchTransform.clear();
            pitchTransformContext.clear();
            return;
        }
        const auto *pitch = clip->params.getParamByName(ParamInfo::Pitch);
        if (!pitch) {
            pitchTransform.clear();
            pitchTransformContext.clear();
            return;
        }

        pitchTransformContext.rebuild(clip);
        CurveTransform::Config config;
        config.kind = CurveTransform::Kind::ModulatePitch;
        config.partitions = pitchTransformContext.partitions();
        const auto clipStart = clip->start();
        config.tickToMilliseconds = [clipStart](const int localTick) {
            return appModel->tickToMs(clipStart + localTick);
        };
        config.pitchBaselineAtTick = [this](const int localTick) {
            return pitchTransformContext.baselineAtTick(localTick);
        };
        pitchTransform.setSource(AppModelUtils::getDrawCurves(pitch->curves(Param::Original)),
                                 AppModelUtils::getDrawCurves(pitch->curves(Param::Edited)),
                                 std::move(config));
    }

    void applyPitchTransformPreview() {
        auto preview = pitchTransform.buildEditedPreview();
        clearPitchPreview();
        pitchPreviewCurves = std::move(preview);
        scheduleSnapshot();
    }

    void cancelPitchTransform(const bool update = true) {
        if (!pitchTransformActive())
            return;
        const auto wasTransforming = pitchTransform.phase() == CurveTransform::Phase::Transforming;
        pitchTransform.cancel();
        clearPitchPreview();
        resetPitchTransformDrag();
        if (wasTransforming)
            finishPitchEdit(EditSessionEndReason::Discard);
        q->setCursor(Qt::ArrowCursor);
        if (update)
            scheduleSnapshot();
    }

    bool beginPitchTransformEditSession() {
        pitchEditSessionId = editSessionManager->beginTransaction(
            AppStatus::EditObjectType::Param, clip->id(), {}, {}, {}, {ParamInfo::Pitch});
        if (pitchEditSessionId == 0)
            return false;
        appStatus->currentEditObject = AppStatus::EditObjectType::Param;
        return true;
    }

    void finishPitchTransform() {
        if (pitchTransform.phase() != CurveTransform::Phase::Transforming)
            return;
        const auto changed = pitchTransform.hasEffectiveChange();
        if (changed) {
            pitchTransformCommitting = true;
            PianoRollUtils::editPitch(pitchPreviewCurves);
            pitchTransformCommitting = false;
        }
        pitchTransform.cancel();
        clearPitchPreview();
        resetPitchTransformDrag();
        finishPitchEdit(changed ? EditSessionEndReason::Commit : EditSessionEndReason::Discard);
        pitchTransformContext.invalidate();
        reloadPitchTransformSource();
        scheduleSnapshot();
    }

    void beginPitchTransformSelection(const QPointF &viewportPosition) {
        if (!pitchTransform.hasSource())
            reloadPitchTransformSource();
        if (!pitchTransform.hasSource())
            return;
        pitchTransformMouseDown = true;
        pitchTransformDragStartViewportPos = viewportPosition;
        pitchTransform.beginSelection(qRound(localTickAt(viewportPosition)));
        applyPitchTransformPreview();
    }

    void mousePressPitchTransform(const QPointF &viewportPosition) {
        const auto phase = pitchTransform.phase();
        if (phase == CurveTransform::Phase::Idle) {
            beginPitchTransformSelection(viewportPosition);
            return;
        }
        if (phase != CurveTransform::Phase::Adjusting)
            return;

        if (pitchTransformFactorHandleRect().contains(viewportPosition)) {
            if (!pitchTransform.beginTransform())
                return;
            if (!beginPitchTransformEditSession()) {
                pitchTransform.cancel();
                clearPitchPreview();
                scheduleSnapshot();
                return;
            }
            pitchTransformMouseDown = true;
            pitchTransformDragStartViewportPos = viewportPosition;
            q->setCursor(Qt::SizeVerCursor);
            scheduleSnapshot();
            return;
        }

        const auto positions = pitchTransformBoundaryPositions();
        const auto nearestIndex = pitchTransformBoundaryIndexAt(viewportPosition.x());
        if (nearestIndex >= 0) {
            pitchTransformMouseDown = true;
            pitchTransformBoundaryDragging = true;
            pitchTransformBoundaryInitialIndex = nearestIndex;
            pitchTransformBoundaryStartPositions = positions;
            pitchTransformDragStartViewportPos = viewportPosition;
            const auto position = positions.at(nearestIndex);
            auto overlapCount = 0;
            for (const auto candidate : positions) {
                if (qFuzzyCompare(candidate + 1.0, position + 1.0))
                    ++overlapCount;
            }
            pitchTransformBoundaryResolved = overlapCount == 1;
            if (pitchTransformBoundaryResolved) {
                pitchTransformBoundary = pitchTransformBoundaryAt(nearestIndex);
                pitchTransform.beginBoundaryDrag(pitchTransformBoundary);
            }
            q->setCursor(Qt::SizeHorCursor);
            return;
        }

        if (pitchTransformVerticalDragAreaContains(viewportPosition)) {
            if (!pitchTransform.beginTransform())
                return;
            if (!beginPitchTransformEditSession()) {
                pitchTransform.cancel();
                clearPitchPreview();
                scheduleSnapshot();
                return;
            }
            pitchTransformMouseDown = true;
            pitchTransformDragStartViewportPos = viewportPosition;
            q->setCursor(Qt::SizeVerCursor);
            scheduleSnapshot();
            return;
        }

        const auto &bounds = pitchTransform.bounds();
        const auto x = viewportPosition.x();
        if (x < pitchTransformViewportX(bounds.c) || x > pitchTransformViewportX(bounds.d))
            cancelPitchTransform();
    }

    void mouseMovePitchTransform(const QPointF &viewportPosition) {
        if (!pitchTransformMouseDown)
            return;
        const auto phase = pitchTransform.phase();
        if (phase == CurveTransform::Phase::Selecting) {
            pitchTransform.updateSelection(qRound(localTickAt(viewportPosition)));
            applyPitchTransformPreview();
            return;
        }
        if (phase == CurveTransform::Phase::Adjusting && pitchTransformBoundaryDragging) {
            const auto delta = viewportPosition.x() - pitchTransformDragStartViewportPos.x();
            if (!pitchTransformBoundaryResolved) {
                constexpr double dragThreshold = 3.0;
                if (std::abs(delta) <= dragThreshold)
                    return;
                const auto resolved =
                    OverlappingHandleResolver::resolve(pitchTransformBoundaryStartPositions,
                                                       pitchTransformBoundaryInitialIndex, delta);
                pitchTransformBoundary = pitchTransformBoundaryAt(resolved);
                pitchTransformBoundaryResolved = true;
                pitchTransform.beginBoundaryDrag(pitchTransformBoundary);
            }
            pitchTransform.updateBoundaryDrag(qRound(localTickAt(viewportPosition)));
            q->setCursor(Qt::SizeHorCursor);
            applyPitchTransformPreview();
            return;
        }
        if (phase == CurveTransform::Phase::Transforming) {
            pitchTransform.updateTransform(viewportPosition.y() -
                                           pitchTransformDragStartViewportPos.y());
            q->setCursor(Qt::SizeVerCursor);
            applyPitchTransformPreview();
        }
    }

    void mouseReleasePitchTransform(const QPointF &viewportPosition) {
        if (!pitchTransformMouseDown)
            return;
        const auto phase = pitchTransform.phase();
        if ((phase == CurveTransform::Phase::Adjusting && pitchTransformBoundaryDragging) ||
            phase == CurveTransform::Phase::Transforming) {
            mouseMovePitchTransform(viewportPosition);
        }
        pitchTransformMouseDown = false;
        if (phase == CurveTransform::Phase::Selecting) {
            pitchTransform.finishSelection(qRound(localTickAt(viewportPosition)));
            applyPitchTransformPreview();
        } else if (phase == CurveTransform::Phase::Adjusting && pitchTransformBoundaryDragging) {
            resetPitchTransformDrag();
            scheduleSnapshot();
        } else if (phase == CurveTransform::Phase::Transforming) {
            finishPitchTransform();
        }
        updatePitchTransformCursor(viewportPosition);
    }

    void finishPitchEdit(const EditSessionEndReason reason) {
        if (pitchEditSessionId != 0 && editSessionManager->hasActiveTransaction() &&
            editSessionManager->activeSession().sessionId == pitchEditSessionId) {
            editSessionManager->endTransaction(pitchEditSessionId, reason);
        }
        pitchEditSessionId = 0;
        if (!editSessionManager->hasActiveTransaction())
            appStatus->currentEditObject = AppStatus::EditObjectType::None;
    }

    bool pitchEditing() const {
        return pitchStrokeButton != Qt::NoButton;
    }

    void cancelPitchEdit(const bool update = true) {
        if (!pitchEditing())
            return;
        clearPitchPreview();
        pitchStrokeButton = Qt::NoButton;
        pitchMouseMoved = false;
        finishPitchEdit(EditSessionEndReason::Discard);
        if (update)
            scheduleSnapshot();
    }

    void beginPitchEdit(const QPointF &viewportPosition, Qt::MouseButton button) {
        if (pitchEditing() || editSessionManager->hasActiveTransaction())
            return;
        const auto *pitch = clip->params.getParamByName(ParamInfo::Pitch);
        if (!pitch)
            return;

        pitchEditType = DrawCurveEditUtils::strokeMode(
            button, editMode == ErasePitch || penEraseIntent() == EditorPenEraser::EraseParam,
            editMode == TracePitch);
        if (pitchEditType == DrawCurveEditUtils::StrokeMode::None)
            return;
        clearPitchPreview();
        for (const auto *curve : pitch->curves(Param::Edited)) {
            if (curve->type() == Curve::Draw)
                MathUtils::binaryInsert(pitchPreviewCurves,
                                        new DrawCurve(*static_cast<const DrawCurve *>(curve)));
        }

        pitchMouseDownPos = pitchPointAt(viewportPosition);
        pitchPreviousPos = pitchMouseDownPos;
        pitchMouseMoved = false;
        if (pitchEditType != DrawCurveEditUtils::StrokeMode::Erase) {
            pitchDrawStroke =
                DrawCurveEditUtils::beginStroke(pitchPreviewCurves, pitchMouseDownPos);
            if (pitchEditType == DrawCurveEditUtils::StrokeMode::Trace) {
                const auto original = AppModelUtils::getDrawCurves(pitch->curves(Param::Original));
                pitchTraceSource.capture(original);
            }
        }

        pitchEditSessionId = editSessionManager->beginTransaction(
            AppStatus::EditObjectType::Param, clip->id(), {}, {}, {}, {ParamInfo::Pitch});
        appStatus->currentEditObject = AppStatus::EditObjectType::Param;
        pitchStrokeButton = button;
        scheduleSnapshot();
    }

    void updatePitchEdit(const QPointF &viewportPosition) {
        if (!pitchEditing())
            return;

        const auto current = pitchPointAt(viewportPosition);
        if (current == pitchPreviousPos)
            return;
        if (current.x() == pitchPreviousPos.x())
            return;
        const auto [startTick, endTick] =
            DrawCurveEditUtils::strokeTickRange(pitchPreviousPos.x(), current.x());

        bool changed = false;
        if (pitchEditType == DrawCurveEditUtils::StrokeMode::Erase) {
            changed = AppModelUtils::eraseDrawCurveRange(pitchPreviewCurves, startTick, endTick);
        } else {
            DrawCurveEditUtils::ValueProvider valueAtTick;
            if (pitchEditType == DrawCurveEditUtils::StrokeMode::Trace) {
                valueAtTick = [this](const int sampleTick) {
                    return pitchTraceSource.valueAt(sampleTick);
                };
            } else {
                valueAtTick = [previous = pitchPreviousPos, current](const int sampleTick) {
                    return std::optional<int>(
                        qRound(MathUtils::linearValueAt(previous, current, sampleTick)));
                };
            }
            changed = DrawCurveEditUtils::updateStroke(pitchPreviewCurves, pitchDrawStroke,
                                                       pitchPreviousPos, current, valueAtTick);
        }

        pitchMouseMoved = pitchMouseMoved || changed;
        mergedPitchCurveCache.invalidate();
        pitchPreviousPos = current;
        scheduleSnapshot();
    }

    void commitPitchEdit(const QPointF &viewportPosition) {
        if (!pitchEditing())
            return;
        updatePitchEdit(viewportPosition);
        if (pitchMouseMoved)
            PianoRollUtils::editPitch(pitchPreviewCurves);
        clearPitchPreview();
        pitchStrokeButton = Qt::NoButton;
        pitchMouseMoved = false;
        finishPitchEdit(EditSessionEndReason::Commit);
        scheduleSnapshot();
    }

    int anchorValueAtSceneY(const double sceneY) const {
        return std::clamp(qRound((127.5 - viewport.sceneYToUnit(sceneY)) * 100.0), 0, 12700);
    }

    double anchorSceneYForValue(const int value) const {
        return viewport.unitToSceneY((12700 - std::clamp(value, 0, 12700) + 50) / 100.0);
    }

    bool beginAnchorEditSession() {
        if (!clip)
            return false;
        if (anchorEditSessionId != 0)
            return true;
        if (editSessionManager->hasActiveTransaction())
            return false;
        anchorEditSessionId = editSessionManager->beginTransaction(
            AppStatus::EditObjectType::Param, clip->id(), {}, {}, {}, {ParamInfo::Pitch});
        if (anchorEditSessionId != 0)
            appStatus->currentEditObject = AppStatus::EditObjectType::Param;
        return anchorEditSessionId != 0;
    }

    void publishAnchors(const QList<AnchorCurve *> &curves) const {
        if (!clip)
            return;
        const auto *pitch = clip->params.getParamByName(ParamInfo::Pitch);
        auto edited = AnchorEditor::replaceAnchors(pitch->curves(Param::Edited), curves);
        clipController->onParamEdited(ParamInfo::Pitch, edited);
        qDeleteAll(edited);
    }

    void finishAnchorEditSession(const AnchorEditor::EditFinishReason reason) {
        const auto sessionId = anchorEditSessionId;
        anchorEditSessionId = 0;
        if (sessionId != 0 && editSessionManager->hasActiveTransaction() &&
            editSessionManager->activeSession().sessionId == sessionId) {
            editSessionManager->endTransaction(sessionId,
                                               reason == AnchorEditor::EditFinishReason::Commit
                                                   ? EditSessionEndReason::Commit
                                                   : EditSessionEndReason::Discard);
        }
        if (!editSessionManager->hasActiveTransaction())
            appStatus->currentEditObject = AppStatus::EditObjectType::None;
    }

    void loadAnchorCurvesFromModel() {
        QList<AnchorCurve *> curves;
        if (clip) {
            if (const auto *pitch = clip->params.getParamByName(ParamInfo::Pitch)) {
                for (auto *curve : pitch->curves(Param::Edited)) {
                    if (curve->type() == Curve::Anchor)
                        curves.append(static_cast<AnchorCurve *>(curve));
                }
            }
        }
        anchorController.loadFromModel(curves);
    }

    void mousePressAnchor(QMouseEvent *event) {
        anchorController.pressAt(scenePositionAt(event->position()), event->button());
    }

    void mouseMoveAnchor(QMouseEvent *event) {
        if (!anchorController.state().cursorInView)
            anchorController.hoverEnter();
        anchorController.moveAt(scenePositionAt(event->position()), event->buttons());
    }

    void mouseReleaseAnchor(QMouseEvent *event) {
        anchorController.releaseAt(scenePositionAt(event->position()), event->button());
    }

    bool keyPressAnchor(QKeyEvent *event) {
        return anchorController.handleKeyPress(event->key());
    }

    void beginNoteEditSession(const QList<int> &noteIds, const bool wholeClipScope = false) {
        if (!clip || noteEditSessionId != 0)
            return;
        noteEditSessionId = editSessionManager->beginTransaction(
            AppStatus::EditObjectType::Note, clip->id(), {}, noteIds, {}, {}, wholeClipScope);
        appStatus->currentEditObject = AppStatus::EditObjectType::Note;
    }

    void finishNoteEditSession(const EditSessionEndReason reason) {
        if (noteEditSessionId != 0 && editSessionManager->hasActiveTransaction() &&
            editSessionManager->activeSession().sessionId == noteEditSessionId) {
            editSessionManager->endTransaction(noteEditSessionId, reason);
        }
        noteEditSessionId = 0;
        if (!editSessionManager->hasActiveTransaction())
            appStatus->currentEditObject = AppStatus::EditObjectType::None;
    }

    void publishNoteEditPreview() const {
        QVector<AppStatus::NoteEditPreview> preview;
        if (!clip) {
            appStatus->pianoRollNoteEditPreview = preview;
            return;
        }

        if (interaction == Interaction::Draw) {
            preview.append({-1, drawStart, drawEnd - drawStart, drawKey});
        } else if (interaction == Interaction::Move) {
            if (copyDrag) {
                // The sources stay where they are, so the thumbnails get the
                // duplicates as transient notes under their own negative ids.
                auto ghostId = -2;
                for (const auto id : appStatus->selectedNotes.get()) {
                    if (const auto *note = clip->findNoteById(id)) {
                        preview.append({ghostId--, note->localStart() + interactionDeltaTick,
                                        note->length(), note->keyIndex() + interactionDeltaKey});
                    }
                }
            } else {
                for (const auto id : appStatus->selectedNotes.get()) {
                    if (const auto *note = clip->findNoteById(id)) {
                        preview.append({id, note->localStart() + interactionDeltaTick,
                                        note->length(), note->keyIndex() + interactionDeltaKey});
                    }
                }
            }
        } else if (interaction == Interaction::ResizeLeft ||
                   interaction == Interaction::ResizeRight) {
            if (const auto *note = clip->findNoteById(interactionNoteId)) {
                const auto start = interaction == Interaction::ResizeLeft
                                       ? note->localStart() + interactionDeltaTick
                                       : note->localStart();
                preview.append({note->id(), start,
                                note->length() + (interaction == Interaction::ResizeLeft
                                                      ? -interactionDeltaTick
                                                      : interactionDeltaTick),
                                note->keyIndex()});
            }
            // Joint drag: the neighbor follows the same boundary on the track side
            if (jointResizeActive) {
                if (const auto *neighbor = clip->findNoteById(jointNeighborId)) {
                    const auto start = interaction == Interaction::ResizeLeft
                                           ? neighbor->localStart()
                                           : neighbor->localStart() + interactionDeltaTick;
                    preview.append({neighbor->id(), start,
                                    neighbor->length() + (interaction == Interaction::ResizeLeft
                                                              ? interactionDeltaTick
                                                              : -interactionDeltaTick),
                                    neighbor->keyIndex()});
                }
            }
        }
        appStatus->pianoRollNoteEditPreview = preview;
    }

    void resetNoteInteraction() {
        setSceneLengthExtension(0);
        interaction = Interaction::None;
        interactionNoteId = -1;
        interactionDeltaTick = 0;
        interactionDeltaKey = 0;
        interactionMinimumLength = 1;
        interactionMoved = false;
        copyDrag = false;
        jointResizeActive = false;
        jointNeighborId = -1;
        drawStart = 0;
        drawEnd = 0;
    }

    void discardNoteInteraction() {
        noteSelection.cancelPress();
        if (interaction == Interaction::None && noteEditSessionId == 0) {
            return;
        }
        appStatus->pianoRollNoteEditPreview = {};
        resetNoteInteraction();
        finishNoteEditSession(EditSessionEndReason::Discard);
        scheduleSnapshot();
    }

    // Everything that must be undone when a pointer interaction is torn down
    // without a release: window deactivation, or a second finger promoting the
    // gesture to navigation.
    void abortPointerInteractions() {
        primaryPointerDown = false;
        hideHoverToolTips();
        disarmEdgeAutoScroll();
        discardNoteInteraction();
        finishNoteErase(EditSessionEndReason::Discard);
        cancelPitchEdit();
        cancelPitchTransform();
        if (editMode == EditPitchAnchor)
            anchorController.cancel();
        interaction = Interaction::None;
        interactionNoteId = -1;
        scheduleSnapshot();
    }

    void beginDrawNote(const QPointF &viewportPosition) {
        discardNoteInteraction();
        syncNoteSelection({});
        noteSelection.clearAnchor();
        interaction = Interaction::Draw;
        const auto step = TimelineSnapUtils::quantizeStep(appStatus->pianoRollQuantize,
                                                          !appStatus->pianoRollQuantizeEnabled);
        const auto snappedStart =
            NoteEditUtils::snapLocalDown(localTickAt(viewportPosition) + clip->start(),
                                         clip->start(), step, appModel->timeline());
        drawStart = std::max(0, snappedStart);
        drawEnd = drawStart + step;
        drawKey = keyAt(viewportPosition);
        beginNoteEditSession({}, true);
        publishNoteEditPreview();
        scheduleSnapshot();
    }

    EditorSelectionUtils::PressResult updateNoteSelection(const Note *note,
                                                          const Qt::KeyboardModifiers modifiers) {
        const auto noteId = note ? note->id() : -1;
        const auto result = noteSelection.press(appStatus->selectedNotes.get(), orderedNoteIds(),
                                                noteId, modifiers);
        syncNoteSelection(result.selection);
        return result;
    }

    void updateContextNoteSelection(const Note *note) {
        noteSelection.cancelPress();
        const auto noteId = note ? note->id() : -1;
        const auto result =
            noteSelection.applyPress(appStatus->selectedNotes.get(), orderedNoteIds(), noteId,
                                     EditorSelectionUtils::SelectionMode::Plain);
        syncNoteSelection(result.selection);
    }

    void mousePress(QMouseEvent *event) {
        if (!clip)
            return;
        hideHoverToolTips();
        wheel.stop();
        viewport.stopAnimation();
        // On a precise-pointer press the touch affordance was just cleared
        // (EditorTouchController sees the event first)
        syncNoteHandleFrame();
        if (editMode == DrawPitch || editMode == ErasePitch || editMode == TracePitch) {
            beginPitchEdit(event->position(), event->button());
            return;
        }
        if (event->button() != Qt::LeftButton) {
            if (pitchTransformEnabled() && event->button() == Qt::RightButton)
                cancelPitchTransform();
            if (!EditorViewGlobal::isPitchEditMode(editMode))
                updateContextNoteSelection(noteContextTargetAt(event->position()).note);
            return;
        }
        if (noteErasing)
            finishNoteErase(EditSessionEndReason::Discard);
        discardNoteInteraction();
        // A pen erase stroke is routed by intent rather than by the toolbar:
        // the armed tool is not switched, so a plain left-button stroke that
        // carries the erase intent becomes the note erase path.
        if (penEraseIntent() == EditorPenEraser::EraseNote) {
            noteErasing = true;
            eraseNoteAt(event->position());
            return;
        }
        if (editMode == EditPitchAnchor) {
            mousePressAnchor(event);
            return;
        }
        if (pitchTransformEnabled()) {
            mousePressPitchTransform(event->position());
            return;
        }
        auto *note = editMode == Select ? noteForSelectionAt(event->position())
                                        : noteAt(event->position());
        if (editMode == EraseNote) {
            noteErasing = true;
            eraseNoteAt(event->position());
            return;
        }
        if (editMode == SplitNote) {
            updateSplitPreview(event->position());
            if (note && splitPreviewNoteId == note->id())
                (void) PianoRollUtils::splitNote(note->id(),
                                                              splitPreviewTick + clip->start());
            clearSplitPreview();
            return;
        }
        if (!noteEditingEnabled())
            return;
        // A tap on the error badge asks for the reason instead of interacting
        if (const auto *badgeNote = errorBadgeAt(event->position())) {
            showErrorToolTip(badgeNote->id(),
                             clip->noteInferenceErrors().value(badgeNote->id()),
                             noteViewportRect(badgeNote));
            return;
        }
        if (editMode == DrawNote) {
            syncNoteSelection({});
            noteSelection.clearAnchor();
            if (const auto *pronunciationNote = pronunciationAt(event->position())) {
                syncNoteSelection({pronunciationNote->id()});
                return;
            }
            if (!note) {
                beginDrawNote(event->position());
                return;
            }
        }
        if (!note) {
            noteSelection.clearAnchor();
            noteSelection.cancelPress();
            interaction = Interaction::RectSelect;
            rubberBandStart = scenePositionAt(event->position());
            rubberBandEnd = rubberBandStart;
            rubberBandBaseSelection = event->modifiers().testFlag(Qt::ControlModifier)
                                          ? appStatus->selectedNotes.get()
                                          : QList<int>();
            syncNoteSelection(rubberBandBaseSelection);
            scheduleSnapshot();
            return;
        }

        // Shift on a resize edge asks for the joint boundary drag: the timeline
        // neighbor on that side has to move with the boundary. A gapped or
        // overlapped neighbor cannot, so the press is refused entirely instead of
        // resizing one note apart from the other. Without a neighbor the plain
        // press path applies.
        const auto pressInteraction = noteInteractionAt(note, event->position());
        NoteAdjacencyUtils::EdgeNeighbor jointNeighbor;
        if (event->modifiers().testFlag(Qt::ShiftModifier)) {
            const auto jointEdge = horizontalEdgeOf(pressInteraction);
            if (jointEdge != EditorResizeUtils::HorizontalEdge::None)
                jointNeighbor = NoteAdjacencyUtils::neighborForEdge(clip, note, jointEdge);
        }
        if (jointNeighbor.neighbor && !jointNeighbor.exactlyAdjacent)
            return;

        const auto selectionResult = updateNoteSelection(
            note, jointNeighbor.neighbor ? Qt::KeyboardModifiers(Qt::NoModifier)
                                         : event->modifiers());
        if (!selectionResult.targetSelected)
            return;

        jointResizeActive = jointNeighbor.neighbor != nullptr;
        jointNeighborId = jointNeighbor.neighbor ? jointNeighbor.neighbor->id() : -1;
        interactionNoteId = note->id();
        interactionStart = note->localStart();
        interactionLength = note->length();
        interactionKey = note->keyIndex();
        mouseDownTick = localTickAt(event->position());
        mouseDownKey = keyAt(event->position());
        interaction = pressInteraction;
        interactionMoved = false;
        if (interaction == Interaction::ResizeLeft || interaction == Interaction::ResizeRight)
            q->setCursor(Qt::SizeHorCursor);
        scheduleSnapshot();
    }

    void mouseMove(QMouseEvent *event) {
        const auto key = keyAt(event->position());
        if (key != hoveredKey) {
            hoveredKey = key;
            emit q->keyHovered(key);
        }
        // Hover and move are both precise pointers; once the affordance is cleared
        // the frame has to disappear with it
        syncNoteHandleFrame();
        if (event->buttons() == Qt::NoButton)
            updateNoteCursor(event->position(), event->modifiers());
        if (event->buttons() == Qt::NoButton)
            updateHoverToolTips(event->position());
        else
            hideHoverToolTips();
        // A pen offering an eraser this tool cannot honour: the stroke is
        // swallowed before it can reach the interaction layer, so no hover move
        // may feed the tool either — the split preview and the anchor hover
        // both promise something the stroke can never do.
        if (event->buttons() == Qt::NoButton &&
            EditorPenController::eraseHintRefused(q->penEraserAction())) {
            clearSplitPreview();
            anchorController.suspendHoverFeedback();
            return;
        }
        if (editMode == EditPitchAnchor) {
            mouseMoveAnchor(event);
            return;
        }
        if (editMode == SplitNote) {
            updateSplitPreview(event->position());
            return;
        }
        if (pitchTransformEnabled()) {
            mouseMovePitchTransform(event->position());
            return;
        }
        if (pitchEditing() && event->buttons().testFlag(pitchStrokeButton)) {
            updatePitchEdit(event->position());
            return;
        }
        if (noteErasing) {
            eraseNoteAt(event->position());
            return;
        }
        continueEdgeDragAt(event->position(), event->modifiers());
    }

    void updateDrawNote(const QPointF &viewportPosition) {
        const auto step = TimelineSnapUtils::quantizeStep(appStatus->pianoRollQuantize,
                                                          !appStatus->pianoRollQuantizeEnabled);
        const auto snappedEnd =
            NoteEditUtils::snapLocalDown(localTickAt(viewportPosition) + clip->start(),
                                         clip->start(), step, appModel->timeline());
        drawEnd = drawStart + NoteEditUtils::lengthForSnappedEnd(drawStart, snappedEnd, step);
        publishNoteEditPreview();
        scheduleSnapshot();
    }

    void updateRubberBandSelection(const QPointF &viewportPosition) {
        rubberBandEnd = scenePositionAt(viewportPosition);
        auto selected = rubberBandBaseSelection;
        auto selection = QRectF(rubberBandStart, rubberBandEnd).normalized();
        if (editMode == IntervalSelect) {
            selection.setTop(0.0);
            selection.setBottom(sceneHeight());
        }
        for (const auto *note : clip->notes()) {
            const QRectF rect(viewport.tickToSceneX(note->localStart()),
                              viewport.unitToSceneY(127 - note->keyIndex()),
                              note->length() * pixelsPerTick(), noteHeight * verticalScale());
            if (selection.intersects(rect) && !selected.contains(note->id()))
                selected.append(note->id());
        }
        syncNoteSelection(selected);
        scheduleSnapshot();
    }

    void mouseRelease(QMouseEvent *event) {
        if (!clip)
            return;
        if (pitchEditing()) {
            if (event->button() == pitchStrokeButton)
                commitPitchEdit(event->position());
            return;
        }
        if (event->button() != Qt::LeftButton)
            return;
        if (editMode == EditPitchAnchor) {
            mouseReleaseAnchor(event);
            return;
        }
        if (pitchTransformEnabled()) {
            mouseReleasePitchTransform(event->position());
            return;
        }
        if (noteErasing) {
            finishNoteErase(EditSessionEndReason::Commit);
            return;
        }
        auto assignedCopies = false;
        if (interaction == Interaction::Draw) {
            const auto committed =
                PianoRollUtils::drawNote(drawStart, drawEnd - drawStart, drawKey);
            appStatus->pianoRollNoteEditPreview = {};
            finishNoteEditSession(committed ? EditSessionEndReason::Commit
                                            : EditSessionEndReason::Discard);
        } else if (interaction != Interaction::None && interaction != Interaction::RectSelect &&
                   interactionNoteId >= 0) {
            if (interactionMoved && interaction == Interaction::Move && copyDrag) {
                // One command for the whole gesture: the copies land together
                // and one undo takes them back. A gesture that stayed on the
                // same tick and key changed nothing, so it creates no copy.
                if (interactionDeltaTick != 0 || interactionDeltaKey != 0) {
                    const auto copies = clipController->onDuplicateNotes(
                        appStatus->selectedNotes.get(), interactionDeltaTick, interactionDeltaKey);
                    if (!copies.isEmpty()) {
                        // Duplicating a selection replaces it with the copies it
                        // produced, so the next gesture grabs the new notes.
                        syncNoteSelection(copies);
                        assignedCopies = true;
                    }
                }
            } else if (interactionMoved && interaction == Interaction::Move) {
                if (interactionDeltaTick != 0 || interactionDeltaKey != 0)
                    clipController->onMoveNotes(appStatus->selectedNotes.get(),
                                                interactionDeltaTick, interactionDeltaKey);
            } else if (interactionMoved && interaction == Interaction::ResizeLeft &&
                       interactionDeltaTick != 0) {
                if (jointResizeActive) {
                    clipController->onResizeNotesSharedBoundary(jointNeighborId, interactionNoteId,
                                                                interactionDeltaTick,
                                                                interactionMinimumLength);
                } else {
                    clipController->onResizeNotesLeft({interactionNoteId}, interactionDeltaTick,
                                                      interactionMinimumLength);
                }
            } else if (interactionMoved && interaction == Interaction::ResizeRight &&
                       interactionDeltaTick != 0) {
                if (jointResizeActive) {
                    clipController->onResizeNotesSharedBoundary(interactionNoteId, jointNeighborId,
                                                                interactionDeltaTick,
                                                                interactionMinimumLength);
                } else {
                    clipController->onResizeNotesRight({interactionNoteId}, interactionDeltaTick,
                                                       interactionMinimumLength);
                }
            }
            appStatus->pianoRollNoteEditPreview = {};
            finishNoteEditSession(interactionMoved ? EditSessionEndReason::Commit
                                                   : EditSessionEndReason::Discard);
        }
        if (!assignedCopies)
            syncNoteSelection(
                noteSelection.release(appStatus->selectedNotes.get(), interactionMoved));
        resetNoteInteraction();
        updateNoteCursor(event->position(), event->modifiers());
        scheduleSnapshot();
    }

    // A modifier change arrives with no pointer event, so the gesture replays its
    // last known pointer position to refresh the preview.
    void onModifierChange(const Qt::KeyboardModifiers modifiers) {
        if (interaction != Interaction::Move && interaction != Interaction::ResizeLeft &&
            interaction != Interaction::ResizeRight)
            return;
        updateInteractionDelta(lastPointerPosition, modifiers);
        scheduleSnapshot();
    }

    void updateInteractionDelta(const QPointF &position, const Qt::KeyboardModifiers modifiers) {
        if (interaction == Interaction::None || interaction == Interaction::Draw)
            return;
        // Ctrl turns a move into a copy, the way the office suites do it: the
        // selected notes stay where they are and a duplicate follows the pointer.
        // Resizing has no duplicate form, so the flag only follows move gestures.
        copyDrag = interaction == Interaction::Move && modifiers.testFlag(Qt::ControlModifier);
        // Alt suspends snapping for the gesture, so the two combine: a Ctrl drag
        // parks the copies on unsnapped positions while Alt is held.
        dragModifiers = modifiers;
        if (!interactionMoved) {
            interactionMoved = true;
            QList<int> ids = interaction == Interaction::Move ? appStatus->selectedNotes.get()
                                                              : QList<int>{interactionNoteId};
            // The joint boundary drag moves the neighbor too, so its inference
            // cache is part of the same edit session
            if (interaction != Interaction::Move && jointResizeActive &&
                !ids.contains(jointNeighborId))
                ids.append(jointNeighborId);
            beginNoteEditSession(ids);
        }
        const bool snapOff =
            !appStatus->pianoRollQuantizeEnabled || modifiers.testFlag(Qt::AltModifier);
        const auto step = TimelineSnapUtils::quantizeStep(appStatus->pianoRollQuantize, snapOff);
        interactionMinimumLength = step;
        const auto rawDelta = localTickAt(position) - mouseDownTick;
        interactionDeltaKey = keyAt(position) - mouseDownKey;

        if (interaction == Interaction::Move) {
            interactionDeltaTick = NoteEditUtils::moveDelta(rawDelta, step);
            int minimumKey = 127;
            int maximumKey = 0;
            int minimumStart = INT_MAX;
            bool found = false;
            for (const auto id : appStatus->selectedNotes.get()) {
                if (const auto *selectedNote = clip->findNoteById(id)) {
                    minimumKey = std::min(minimumKey, selectedNote->keyIndex());
                    maximumKey = std::max(maximumKey, selectedNote->keyIndex());
                    minimumStart = std::min(minimumStart, selectedNote->localStart());
                    found = true;
                }
            }
            if (found) {
                interactionDeltaKey =
                    std::clamp(interactionDeltaKey, -minimumKey, 127 - maximumKey);
                interactionDeltaTick =
                    NoteResizeUtils::clampLeftMoveDelta(interactionDeltaTick, minimumStart);
            }
        } else if (interaction == Interaction::ResizeLeft) {
            const auto snappedTick = NoteEditUtils::snapLocalDown(
                localTickAt(position) + clip->start(), clip->start(), step, appModel->timeline());
            if (jointResizeActive) {
                const auto *neighbor = clip->findNoteById(jointNeighborId);
                interactionDeltaTick =
                    neighbor ? NoteEditUtils::jointBoundaryDelta(neighbor->length(),
                                                                 interactionLength,
                                                                 interactionStart, snappedTick, step)
                             : 0;
            } else {
                interactionDeltaTick = NoteEditUtils::leftResizeDelta(
                    interactionStart, interactionLength, snappedTick, step);
            }
        } else if (interaction == Interaction::ResizeRight) {
            const auto snappedTick = NoteEditUtils::snapLocalNearest(
                localTickAt(position) + clip->start(), clip->start(), step, appModel->timeline());
            if (jointResizeActive) {
                const auto *neighbor = clip->findNoteById(jointNeighborId);
                interactionDeltaTick =
                    neighbor ? NoteEditUtils::jointBoundaryDelta(interactionLength,
                                                                 neighbor->length(),
                                                                 interactionStart + interactionLength,
                                                                 snappedTick, step)
                             : 0;
            } else {
                interactionDeltaTick = NoteEditUtils::rightResizeDelta(
                    interactionStart, interactionLength, snappedTick, step);
            }
        }
        publishNoteEditPreview();
    }

    void scheduleSnapshot() {
        q->requestSnapshot();
    }

    void rebuildSnapshot(EditorRhiFrameData &frame) {
        vertices = std::move(frame.solidVertices);
        vertices.clear();
        roundedRects = std::move(frame.roundedRects);
        roundedRects.clear();
        drawList = std::move(frame.drawList);
        drawList.clear();
        dpr = q->deviceScale();
        const auto coordinates = q->rasterCoordinates(viewport.offset() * dpr);
        rasterCamera = coordinates.rasterCamera;
        windowPixelOrigin = coordinates.windowPixelOrigin;
        frame.physicalCameraOffset = coordinates.sceneGraphCamera;
        glyphAtlas.beginFrame();

        if (clip && q->width() > 0 && q->height() > 0) {
            const auto localStart = viewport.startTick();
            const auto localEnd = viewport.endTick();
            const auto sceneTop = verticalOffset();
            const auto sceneBottom = sceneTop + q->physicalViewportSize().height() / dpr;

            appendBackground(localStart, localEnd, sceneTop, sceneBottom);
            appendTimeline(localStart, localEnd, sceneTop, sceneBottom);
            vertices.append(ghostLayer.ensureUpToDate(
                &ghostNotes, clip->start(), viewport.tickToSceneX(0.0), pixelsPerTick(),
                noteHeight * verticalScale(), dpr, localStart, localEnd, sceneTop,
                sceneBottom));
            appendNotes(localStart, localEnd);
            appendCopyGhosts(localStart, localEnd);
            appendPastePreview(localStart, localEnd);
            appendPitch(localStart, localEnd);
            appendAnchors(localStart, localEnd);
            appendClipMask(localStart, localEnd, sceneTop, sceneBottom);
            appendNoteErrorBadges(localStart, localEnd);
            appendNoteHandles();
            const auto lastX = (lastPlaybackPosition - clip->start()) * pixelsPerTick();
            q->appendPreviousPlayhead(vertices, lastX * dpr, viewport.offset() * dpr,
                                      q->lastPlayPosIndicatorColor());
            appendRubberBand();
            appendSplitPreview();
        }
        noteHandleFrameShown = noteHandleFrameVisible();
        frame.clearColor = q->whiteKeyColor();
        drawList.finish(vertices.size());
        frame.solidVertices = std::move(vertices);
        frame.roundedRects = std::move(roundedRects);
        frame.drawList = std::move(drawList);
        glyphAtlas.populateTextureBatches(frame.textureBatches);
    }

private:
    QRectF noteSceneRect(const Note *note) const {
        if (!note)
            return {};
        return {viewport.tickToSceneX(note->localStart()),
                viewport.unitToSceneY(127 - note->keyIndex()), note->length() * pixelsPerTick(),
                noteHeight * verticalScale()};
    }

    QRectF focusSceneRect(const HistoryFocus &focus, QList<int> *resolvedIds = nullptr) const {
        QRectF bounds;
        for (const auto id : focus.objectIds) {
            if (const auto *note = clip->findNoteById(id)) {
                if (resolvedIds)
                    resolvedIds->append(id);
                const auto rect = noteSceneRect(note);
                bounds = bounds.isNull() ? rect : bounds.united(rect);
            }
        }
        if (!bounds.isNull())
            return bounds;

        const auto localStart =
            focus.ticksAreLocal ? focus.tickStart : focus.tickStart - clip->start();
        const auto localEnd = focus.ticksAreLocal ? focus.tickEnd : focus.tickEnd - clip->start();
        const auto keyHeight = noteHeight * verticalScale();
        const auto top = (127.0 - focus.valueEnd) * keyHeight;
        const auto bottom = (127.0 - focus.valueStart) * keyHeight + keyHeight;
        return {localStart * pixelsPerTick(), top,
                std::max(1.0, (localEnd - localStart) * pixelsPerTick()),
                std::max(keyHeight, bottom - top)};
    }

    bool ensureSceneRectVisible(const QRectF &rect, const double xMargin, const double yMargin,
                                const bool animated) {
        const auto bounds = rect.normalized();
        if (!bounds.isValid() || !std::isfinite(bounds.left()) || !std::isfinite(bounds.top()) ||
            !std::isfinite(bounds.right()) || !std::isfinite(bounds.bottom())) {
            return false;
        }
        return viewport.ensureVisible(bounds, xMargin, yMargin, animated);
    }

    double pixelsPerTick() const {
        return pixelsPerQuarterNote * horizontalScale() / AppGlobal::ticksPerQuarterNote;
    }

    double sceneWidth() const {
        return clip ? viewport.tickToSceneX(effectiveSceneLength()) : q->width();
    }

    double sceneHeight() const {
        return viewport.unitToSceneY(128.0);
    }

    void appendVertex(const double x, const double y, const QColor &color,
                      const float coverage = 1.0f) {
        const auto alpha = static_cast<float>(color.alphaF());
        vertices.append({static_cast<float>(x), static_cast<float>(y),
                         static_cast<float>(color.redF()) * alpha,
                         static_cast<float>(color.greenF()) * alpha,
                         static_cast<float>(color.blueF()) * alpha, alpha, coverage});
    }

    void appendPhysicalRect(const double left, const double top, const double right,
                            const double bottom, const QColor &color) {
        if (right <= left || bottom <= top || color.alpha() == 0)
            return;
        appendVertex(left, top, color);
        appendVertex(right, top, color);
        appendVertex(right, bottom, color);
        appendVertex(left, top, color);
        appendVertex(right, bottom, color);
        appendVertex(left, bottom, color);
    }

    void appendLogicalRect(const QRectF &rect, const QColor &color) {
        appendPhysicalRect(rect.left() * dpr, rect.top() * dpr, rect.right() * dpr,
                           rect.bottom() * dpr, color);
    }

    void appendPixelAlignedVerticalLine(const double x, const double top, const double bottom,
                                        const QColor &color, const double logicalWidth = 1.0) {
        EditorRhiGeometry::appendAntialiasedVerticalLine(vertices, x * dpr, top * dpr, bottom * dpr,
                                                         logicalWidth * dpr, color,
                                                         rasterCamera.x());
    }

    void appendPixelAlignedHorizontalLine(const double y, const double left, const double right,
                                          const QColor &color) {
        EditorRhiGeometry::appendAntialiasedHorizontalLine(
            vertices, y * dpr, (left - 0.5) * dpr, (right + 0.5) * dpr, dpr, color,
            rasterCamera.y());
    }

    void appendLine(const QPointF &from, const QPointF &to, const double logicalWidth,
                    const QColor &color) {
        const QPointF p1 = from * dpr;
        const QPointF p2 = to * dpr;
        const auto dx = p2.x() - p1.x();
        const auto dy = p2.y() - p1.y();
        const auto length = std::hypot(dx, dy);
        if (length <= 0.0001)
            return;
        const auto halfWidth = logicalWidth * dpr * 0.5;
        const QPointF normal(-dy / length * halfWidth, dx / length * halfWidth);
        const auto a = p1 + normal;
        const auto b = p2 + normal;
        const auto c = p2 - normal;
        const auto d = p1 - normal;
        appendVertex(a.x(), a.y(), color);
        appendVertex(b.x(), b.y(), color);
        appendVertex(c.x(), c.y(), color);
        appendVertex(a.x(), a.y(), color);
        appendVertex(c.x(), c.y(), color);
        appendVertex(d.x(), d.y(), color);
    }

    void appendBackground(const double localStart, const double localEnd, const double sceneTop,
                          const double sceneBottom) {
        const auto left = localStart * pixelsPerTick();
        const auto right = localEnd * pixelsPerTick();
        const auto white = q->whiteKeyColor();
        const auto black = q->blackKeyColor();
        const auto octave = q->octaveDividerColor();
        appendLogicalRect(QRectF(left, sceneTop, right - left, sceneBottom - sceneTop), white);

        const auto firstKey =
            std::min(127, static_cast<int>(std::ceil(127.0 - viewport.sceneYToUnit(sceneTop))));
        const auto lastKey =
            std::max(0, static_cast<int>(std::floor(127.0 - viewport.sceneYToUnit(sceneBottom))));
        const auto rowHeight = noteHeight * verticalScale();
        for (int key = firstKey; key >= lastKey; --key) {
            const auto y = viewport.unitToSceneY(127 - key);
            EditorRhiGeometry::appendAntialiasedRect(
                vertices, {left * dpr, y * dpr, (right - left) * dpr, rowHeight * dpr},
                PianoPaintUtils::isWhiteKey(key) ? white : black, rasterCamera);
            if ((key + 1) % 12 == 0)
                appendPixelAlignedHorizontalLine(y, left, right, octave);
        }
    }

    void appendTimeline(const double localStart, const double localEnd, const double sceneTop,
                        const double sceneBottom) {
        const auto globalStart = localStart + clip->start();
        const auto globalEnd = localEnd + clip->start();
        const auto width = std::max(1.0, (localEnd - localStart) * pixelsPerTick());
        const auto bar = q->barLineColor();
        const auto beat = q->beatLineColor();
        const auto common = q->commonLineColor();
        timelineEmitter.emitLines(
            appModel->timeline(), appStatus->pianoRollQuantize, globalStart, globalEnd, width, bar,
            beat, common, [this, sceneTop, sceneBottom](const int tick, const QColor &color) {
                const auto x = (tick - clip->start()) * pixelsPerTick();
                appendPixelAlignedVerticalLine(x, sceneTop, sceneBottom, color);
            });
    }

    void appendFullNoteShape(const QRectF &rect, const QColor &fill, const QColor &border) {
        if (rect.isEmpty())
            return;
        const auto bounds = EditorItemGeometry::noteItemBounds(rect);
        const auto physical =
            EditorItemGeometry::scaledRect(EditorItemGeometry::notePaintRect(bounds), dpr);
        const auto radius = EditorItemGeometry::adaptiveCornerRadius(
            physical, EditorItemGeometry::noteCornerRadius * dpr);
        const auto offset = roundedRects.size();
        EditorRhiGeometry::appendOutlinedRectQuad(roundedRects, physical, radius,
                                                  EditorItemGeometry::noteBorderWidth * dpr, fill,
                                                  border);
        drawList.appendRoundedRect(offset, roundedRects.size() - offset, vertices.size());
    }

    void appendCompactNoteShape(const QRectF &rect, const QColor &fill) {
        const auto bounds = EditorItemGeometry::noteItemBounds(rect);
        const auto width = std::max(2.0, bounds.width() - EditorItemGeometry::noteBorderWidth);
        const auto height = std::max(2.0, bounds.height() - EditorItemGeometry::noteBorderWidth);
        appendLogicalRect(QRectF(bounds.left() + EditorItemGeometry::noteBorderWidth * 0.5,
                                 bounds.top() + EditorItemGeometry::noteBorderWidth * 0.5, width,
                                 height),
                          fill);
    }

    // The resize handle frame on the selected note. Shares NoteHandleGeometry's
    // shape contract with the Legacy backend: the frame is a ring — a rounded
    // rectangle with a note-sized hole whose four edges land on the note's visible
    // edges; the left/right vertical bands are far thicker than the top/bottom
    // horizontal ones, and only the outer edge gets a thin outline.
    void appendNoteHandles() {
        const auto *note = framedNote();
        if (!note)
            return;
        const auto modelRect = noteDrawSceneRect(note);
        // Same convention as the geometry helpers: the rectangle is already in the
        // target unit and scale only multiplies the constants proportionally (the
        // same usage as EditorItemGeometry::notePaintRect)
        const auto physicalRect = QRectF(modelRect.topLeft() * dpr, modelRect.size() * dpr);
        const auto inner = NoteHandleGeometry::innerRect(physicalRect, dpr);
        if (inner.isEmpty())
            return;

        const auto fill = q->noteHandleFillColor();
        const auto border = q->noteHandleBorderColor();
        const auto logicalToPhysical = [this](const double logical) { return logical * dpr; };

        EditorRhiGeometry::appendRoundedRectRing(
            vertices, inner, NoteHandleGeometry::innerRadius(physicalRect, dpr),
            logicalToPhysical(NoteHandleGeometry::sideBandWidth),
            logicalToPhysical(NoteHandleGeometry::capBandWidth), fill, 0.5);

        // Stroke only the outer edge
        const auto outlineInset = logicalToPhysical(NoteHandleGeometry::outlineWidth) * 0.5;
        const auto outer = NoteHandleGeometry::outerRect(physicalRect, dpr);
        EditorRhiGeometry::appendRoundedRectStroke(
            vertices, outer.adjusted(outlineInset, outlineInset, -outlineInset, -outlineInset),
            NoteHandleGeometry::outerRadius(physicalRect, dpr) - outlineInset,
            logicalToPhysical(NoteHandleGeometry::outlineWidth), border);

        // The grip indicator line centered in each vertical band
        const auto gripColor = q->noteHandleGripColor();
        for (const auto right : {false, true}) {
            const auto grip = NoteHandleGeometry::gripRect(physicalRect, right, dpr);
            if (grip.isEmpty())
                continue;
            EditorRhiGeometry::appendAntialiasedVerticalLine(
                vertices, grip.center().x(), grip.top(), grip.bottom(), grip.width(), gripColor,
                rasterCamera.x());
        }
    }

    void appendNoteText(const QRectF &rect, const QString &lyric, const QString &pronunciation,
                        const QColor &foreground, const QColor &background,
                        const QColor &pronunciationColor, const bool editingLyric,
                        const bool editingPronunciation) {
        if (editingLyric)
            return;

        const auto font = lyricFont();
        const QFontMetricsF metrics(font);
        const auto bounds = EditorItemGeometry::noteItemBounds(rect);
        const auto layout = NoteLyricPresentation::layout(bounds, lyric, font, horizontalScale());

        const auto physicalTextRect =
            QRectF(layout.textRect.topLeft() * dpr, layout.textRect.size() * dpr);
        const auto textTop =
            physicalTextRect.top() + (physicalTextRect.height() - metrics.height() * dpr) * 0.5;
        if (layout.isVisible()) {
            const auto lyricSpan = glyphAtlas.appendText(
                layout.displayText, font, QPointF(physicalTextRect.left(), textTop), foreground,
                physicalTextRect, dpr, rasterCamera, windowPixelOrigin, background);
            drawList.appendTexture(lyricSpan, vertices.size());
        }

        if (pronunciation.isEmpty() || editingPronunciation ||
            metrics.horizontalAdvance(pronunciation) >= layout.textRect.width() ||
            metrics.height() >= layout.textRect.height()) {
            return;
        }
        QFont pronunciationFont = q->canvasFont();
        const double inset = EditorItemGeometry::noteBorderWidth + 2.0;
        const auto pronunciationRect = EditorItemGeometry::scaledRect(
            pronunciationBounds(rect).adjusted(inset, 0.0, -inset, 0.0), dpr);
        const auto textCenterY =
            pronunciationRect.top() / dpr + QFontMetricsF(pronunciationFont).height() / 2;
        const auto key = keyAt({0.0, textCenterY - verticalOffset()});
        const auto rowColor =
            PianoPaintUtils::isWhiteKey(key) ? q->whiteKeyColor() : q->blackKeyColor();
        const auto pronunciationSpan = glyphAtlas.appendText(
            pronunciation, pronunciationFont, pronunciationRect.topLeft(), pronunciationColor,
            pronunciationRect, dpr, rasterCamera, windowPixelOrigin, rowColor);
        drawList.appendTexture(pronunciationSpan, vertices.size());
    }

    QColor noteErrorMarkColor() const {
        return ThemeManager::instance()->semanticColor(QStringLiteral("piano.roll.noteErrorMark"));
    }

    // The dismiss-circle badge rasterized white so the atlas vertex color tints
    // it, matching the glyph coverage convention
    const QImage &noteErrorMarkImage() {
        const auto physicalSize = qRound(
            PianoRollUtils::noteErrorBadgeSize().width() * dpr);
        if (noteErrorMarkIconPhysicalSize != physicalSize || noteErrorMarkIcon.isNull()) {
            noteErrorMarkIconPhysicalSize = physicalSize;
            noteErrorMarkIcon =
                IconUtils::renderTintedSvgPixmap(QStringLiteral(":svg/icons/dismiss_circle_16_regular.svg"),
                                                  QSize(physicalSize, physicalSize), Qt::white, 1.0)
                    .toImage()
                    .convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
        return noteErrorMarkIcon;
    }

    void appendNoteErrorBadges(const double localStart, const double localEnd) {
        if (!clip)
            return;
        const auto &errors = clip->noteInferenceErrors();
        if (errors.isEmpty())
            return;
        const auto markColor = noteErrorMarkColor();
        if (!markColor.isValid() || markColor.alpha() == 0)
            return;
        const auto &icon = noteErrorMarkImage();
        if (icon.isNull())
            return;
        const auto imageKey = QStringLiteral("noteErrorMark\n%1").arg(noteErrorMarkIconPhysicalSize);
        for (const auto *note : clip->notes()) {
            if (erasedNoteIds.contains(note->id()))
                continue;
            if (!errors.contains(note->id()))
                continue;
            double draggedStart = 0.0;
            double draggedEnd = 0.0;
            const auto rect = noteDrawSceneRect(note, &draggedStart, &draggedEnd);
            if (draggedEnd < localStart || draggedStart > localEnd)
                continue;
            const auto badgeRect = PianoRollUtils::noteErrorBadgeRect(rect);
            const auto span = glyphAtlas.appendImage(
                imageKey, icon, QPointF(badgeRect.left() * dpr, badgeRect.top() * dpr), markColor,
                {}, rasterCamera);
            drawList.appendTexture(span, vertices.size());
        }
    }

    // Geometry of the note being dragged (**scene** logical pixels, without the
    // camera offset: the projection matrix subtracts the offset from the vertices).
    // The handle frame must follow the same geometry, or it would stay at the
    // note's old position while resizing. Culling needs local ticks within the
    // clip, so the dragged local start/end are output here as well.
    QRectF noteDrawSceneRect(const Note *note, double *localNoteStart = nullptr,
                             double *localNoteEnd = nullptr) const {
        auto noteStart = note->localStart();
        auto noteLength = note->length();
        auto noteKey = note->keyIndex();
        const auto selected = appStatus->selectedNotes.get().contains(note->id());
        // A copy gesture leaves the notes where they are: only the ghosts follow.
        if (selected && interaction == Interaction::Move && !copyDrag) {
            noteStart += interactionDeltaTick;
            noteKey += interactionDeltaKey;
        } else if (note->id() == interactionNoteId && interaction == Interaction::ResizeLeft) {
            noteStart += interactionDeltaTick;
            noteLength -= interactionDeltaTick;
        } else if (note->id() == interactionNoteId && interaction == Interaction::ResizeRight) {
            noteLength += interactionDeltaTick;
        } else if (jointResizeActive && note->id() == jointNeighborId &&
                   (interaction == Interaction::ResizeLeft ||
                    interaction == Interaction::ResizeRight)) {
            // The neighbor follows the dragged shared boundary: it lengthens while
            // the pressed note's left edge moves, and shifts + shrinks under a
            // right-edge drag
            if (interaction == Interaction::ResizeLeft) {
                noteLength += interactionDeltaTick;
            } else {
                noteStart += interactionDeltaTick;
                noteLength -= interactionDeltaTick;
            }
        }
        if (localNoteStart)
            *localNoteStart = noteStart;
        if (localNoteEnd)
            *localNoteEnd = noteStart + noteLength;
        return {viewport.tickToSceneX(noteStart), viewport.unitToSceneY(127 - noteKey),
                noteLength * pixelsPerTick(), noteHeight * verticalScale()};
    }

    void appendNotes(const double localStart, const double localEnd) {
        const auto *palette = AppColorPalette::instance();
        const auto normalFill = palette->noteBackground(trackColorIndex);
        const auto normalBorder = palette->noteBorder(trackColorIndex);
        const auto selectedFill = palette->noteBackgroundSelected(trackColorIndex);
        const auto selectedBorder = q->noteSelectedBorderColor();
        const auto overlappedFill = palette->noteBackgroundOverlapped(trackColorIndex);
        const auto overlappedBorder = palette->noteBorderOverlapped(trackColorIndex);
        const auto editingFill = palette->noteBackgroundEditingPitch(trackColorIndex);
        const auto editingBorder = palette->noteBorderEditingPitch(trackColorIndex);
        const auto normalForeground = palette->noteForeground(trackColorIndex);
        const auto overlappedForeground = palette->noteForegroundOverlapped(trackColorIndex);
        const auto editingForeground = palette->noteForegroundEditingPitch(trackColorIndex);
        const auto editingPitch = EditorViewGlobal::isPitchEditMode(editMode);
        const auto selectedNotes = appStatus->selectedNotes.get();
        for (const auto *note : clip->notes()) {
            if (erasedNoteIds.contains(note->id()))
                continue;
            const auto selected = selectedNotes.contains(note->id());
            double draggedStart = 0.0;
            double draggedEnd = 0.0;
            const auto rect = noteDrawSceneRect(note, &draggedStart, &draggedEnd);
            if (draggedEnd < localStart)
                continue;
            if (draggedStart > localEnd)
                continue;
            const auto overlapped = note->overlapped();
            const auto fill = selected       ? selectedFill
                              : overlapped   ? overlappedFill
                              : editingPitch ? editingFill
                                             : normalFill;
            const auto border = selected       ? selectedBorder
                                : overlapped   ? overlappedBorder
                                : editingPitch ? editingBorder
                                               : normalBorder;
            const auto foreground = selected       ? normalForeground
                                    : overlapped   ? overlappedForeground
                                    : editingPitch ? editingForeground
                                                   : normalForeground;
            if (NoteLyricPresentation::usesCompactRendering(horizontalScale())) {
                appendCompactNoteShape(rect, selected       ? selectedFill
                                             : overlapped   ? overlappedBorder
                                             : editingPitch ? editingBorder
                                                            : normalFill);
                continue;
            }
            appendFullNoteShape(rect, fill, border);

            const auto pronunciation = note->pronunciation();
            const auto editingLyric =
                inlineEditField == InlineEditField::Lyric && inlineEditingNoteId == note->id();
            const auto editingPronunciation = inlineEditField == InlineEditField::Pronunciation &&
                                              inlineEditingNoteId == note->id();
            appendNoteText(rect, note->lyric(), pronunciation.result(), foreground, fill,
                           pronunciation.isEdited() ? palette->phonemeEdited(trackColorIndex)
                                                    : q->pronunciationTextColor(),
                           editingLyric, editingPronunciation);
        }
        if (interaction == Interaction::Draw && drawEnd > drawStart) {
            const QRectF rect(
                viewport.tickToSceneX(drawStart), viewport.unitToSceneY(127 - drawKey),
                (drawEnd - drawStart) * pixelsPerTick(), noteHeight * verticalScale());
            if (NoteLyricPresentation::usesCompactRendering(horizontalScale())) {
                appendCompactNoteShape(rect, selectedFill);
            } else {
                appendFullNoteShape(rect, selectedFill, selectedBorder);
                appendNoteText(rect, PianoRollUtils::defaultLyricForNewNote(clip), {},
                               normalForeground, selectedFill, q->pronunciationTextColor(), false,
                               false);
            }
        }
    }

    void appendPastePreview(const double localStart, const double localEnd) {
        if (pastePreviewNotes.isEmpty())
            return;
        const auto *palette = AppColorPalette::instance();
        auto fill = palette->noteBackground(trackColorIndex);
        auto border = palette->noteBorder(trackColorIndex);
        auto foreground = palette->noteForeground(trackColorIndex);
        auto overlappedFill = palette->noteBackgroundOverlapped(trackColorIndex);
        auto overlappedBorder = palette->noteBorderOverlapped(trackColorIndex);
        auto overlappedForeground = palette->noteForegroundOverlapped(trackColorIndex);
        auto pronunciationEdited = palette->phonemeEdited(trackColorIndex);
        auto pronunciationNormal = q->pronunciationTextColor();
        constexpr double opacity = 0.35;
        const auto applyOpacity = [opacity](QColor &color) {
            color.setAlphaF(color.alphaF() * opacity);
        };
        applyOpacity(fill);
        applyOpacity(border);
        applyOpacity(foreground);
        applyOpacity(overlappedFill);
        applyOpacity(overlappedBorder);
        applyOpacity(overlappedForeground);
        applyOpacity(pronunciationEdited);
        applyOpacity(pronunciationNormal);

        for (const auto &note : pastePreviewNotes) {
            const auto noteEnd = note.localStart + note.length;
            if (noteEnd < localStart || note.localStart > localEnd)
                continue;
            const QRectF rect(viewport.tickToSceneX(note.localStart),
                              viewport.unitToSceneY(127 - note.keyIndex),
                              note.length * pixelsPerTick(), noteHeight * verticalScale());
            const auto noteFill = note.overlapped ? overlappedFill : fill;
            const auto noteBorder = note.overlapped ? overlappedBorder : border;
            const auto noteForeground = note.overlapped ? overlappedForeground : foreground;
            if (NoteLyricPresentation::usesCompactRendering(horizontalScale())) {
                appendCompactNoteShape(rect, note.overlapped ? noteBorder : noteFill);
                continue;
            }
            appendFullNoteShape(rect, noteFill, noteBorder);
            appendNoteText(rect, note.lyric, note.pronunciation, noteForeground, noteFill,
                           note.pronunciationEdited ? pronunciationEdited : pronunciationNormal,
                           false, false);
        }
    }

    // The duplicates a Ctrl drag paints under the pointer. They have no model
    // identity: the copies only exist once the gesture commits.
    void appendCopyGhosts(const double localStart, const double localEnd) {
        if (!copyDrag || !interactionMoved || interaction != Interaction::Move)
            return;
        const auto *palette = AppColorPalette::instance();
        auto fill = palette->noteBackground(trackColorIndex);
        auto border = palette->noteBorder(trackColorIndex);
        auto foreground = palette->noteForeground(trackColorIndex);
        auto pronunciation = q->pronunciationTextColor();
        constexpr double opacity = 0.35;
        for (auto *color : {&fill, &border, &foreground, &pronunciation})
            color->setAlphaF(color->alphaF() * opacity);
        const auto compact = NoteLyricPresentation::usesCompactRendering(horizontalScale());
        for (const auto id : appStatus->selectedNotes.get()) {
            const auto *note = clip->findNoteById(id);
            if (!note)
                continue;
            const auto start = note->localStart() + interactionDeltaTick;
            if (start + note->length() < localStart || start > localEnd)
                continue;
            const QRectF rect(viewport.tickToSceneX(start),
                              viewport.unitToSceneY(127 - note->keyIndex() - interactionDeltaKey),
                              note->length() * pixelsPerTick(), noteHeight * verticalScale());
            if (compact) {
                appendCompactNoteShape(rect, fill);
                continue;
            }
            appendFullNoteShape(rect, fill, border);
            appendNoteText(rect, note->lyric(), note->pronunciation().result(), foreground, fill,
                           pronunciation, false, false);
        }
    }

    const AnchorEditor::AnchorOverlayState &anchorOverlayState() const {
        return anchorController.state();
    }

    void appendPitch(const double localStart, const double localEnd) {
        const auto *pitch = clip->params.getParamByName(ParamInfo::Pitch);
        if (!pitch)
            return;
        const auto original = AppModelUtils::getDrawCurves(pitch->curves(Param::Original));
        const auto edited = pitchEditing() || pitchTransformActive()
                                ? pitchPreviewCurves
                                : AppModelUtils::getDrawCurves(pitch->curves(Param::Edited));
        const auto anchorCoverage = PitchDisplayStrategy::anchorCoverage(anchorOverlayState());
        const auto mode = PitchDisplayStrategy::displayModeForEditMode(editMode);
        const auto layers = PitchDisplayStrategy::displayLayers(mode, edited, anchorCoverage);

        const QList<DrawCurve *> *merged = nullptr;
        if (std::any_of(layers.cbegin(), layers.cend(), [](const PitchDisplayLayer &layer) {
                return layer.curveSource == PitchDisplayCurveSource::Merged;
            })) {
            merged = &mergedPitchCurveCache.mergedCurves(original, edited);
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
            auto color = layer.colorRole == PitchDisplayColorRole::Original
                             ? q->paramOriginalCurveColor()
                             : q->paramEditedCurveColor();
            color.setAlpha(std::min(color.alpha(), layer.maximumAlpha));
            appendPitchLayer(*curves, localStart, localEnd, color, layer.hiddenCoverage,
                             layer.dashedCoverage);
        }
        appendPitchTransformOverlay();
    }

    void appendPitchTransformOverlay() {
        if (!pitchTransformEnabled() || !pitchTransformActive() ||
            !pitchTransform.bounds().isValid()) {
            return;
        }

        const auto &bounds = pitchTransform.bounds();
        const auto c = bounds.c * pixelsPerTick();
        const auto a = bounds.a * pixelsPerTick();
        const auto b = bounds.b * pixelsPerTick();
        const auto d = bounds.d * pixelsPerTick();
        const auto top = verticalOffset();
        const auto height = q->height();
        const auto semanticColor = [](const char *name) {
            return ThemeManager::instance()->semanticColor(QString::fromLatin1(name));
        };

        const auto shoulderColor = semanticColor("editor.transform.shoulderFill");
        const auto targetColor = semanticColor("editor.transform.targetFill");
        appendLogicalRect(QRectF(c, top, a - c, height), shoulderColor);
        appendLogicalRect(QRectF(a, top, b - a, height), targetColor);
        appendLogicalRect(QRectF(b, top, d - b, height), shoulderColor);

        constexpr double boundaryLineWidth = 1.5;
        const auto boundaryColor = semanticColor("editor.transform.boundary");
        const auto boundaryHoverColor = semanticColor("editor.transform.boundaryHover");
        int boundaryIndex = 0;
        for (const auto x : {c, a, b, d}) {
            appendPixelAlignedVerticalLine(
                x, top, top + height,
                boundaryIndex == pitchTransformHoveredBoundary ? boundaryHoverColor : boundaryColor,
                boundaryLineWidth);
            ++boundaryIndex;
        }

        if (pitchTransform.phase() != CurveTransform::Phase::Adjusting &&
            pitchTransform.phase() != CurveTransform::Phase::Transforming) {
            return;
        }

        const auto viewportHandle = pitchTransformFactorHandleRect();
        const QRectF sceneHandle(viewportHandle.translated(horizontalOffset(), verticalOffset()));
        const QRectF physicalHandle(sceneHandle.topLeft() * dpr, sceneHandle.size() * dpr);
        EditorRhiGeometry::appendRoundedRect(vertices, physicalHandle, 4.0 * dpr,
                                             semanticColor("editor.transform.handleFill"));
        EditorRhiGeometry::appendRoundedRectStroke(vertices, physicalHandle, 4.0 * dpr,
                                                   boundaryLineWidth * dpr,
                                                   semanticColor("editor.transform.handleBorder"));

        const auto text = QString::number(qRound(pitchTransform.factor() * 100.0)) + "%";
        const auto font = q->canvasFont();
        const QFontMetricsF metrics(font);
        const auto textWidth = metrics.horizontalAdvance(text) * dpr;
        const auto textHeight = metrics.height() * dpr;
        const QPointF textPosition(physicalHandle.center().x() - textWidth * 0.5,
                                   physicalHandle.center().y() - textHeight * 0.5);
        const auto span =
            glyphAtlas.appendText(text, font, textPosition,
                                  semanticColor("editor.transform.handleText"), physicalHandle, dpr,
                                  rasterCamera, windowPixelOrigin);
        drawList.appendTexture(span, vertices.size());
    }

    QVector<QPointF> pitchCurvePoints(const DrawCurve &curve, const double localStart,
                                      const double localEnd) const {
        const auto &values = curve.values();
        const auto start = curve.localStart();
        const auto indices =
            CurveRenderUtils::sampleCurve(curve, localStart, localEnd, pixelsPerTick(), dpr)
                .pointIndices;
        if (indices.isEmpty())
            return {};

        QVector<QPointF> points;
        points.reserve(indices.size());
        for (const auto index : indices) {
            const auto tick = start + index * curve.step;
            const auto x = tick * pixelsPerTick();
            const auto value = MathUtils::clip(values.at(index), 0, 12700);
            const auto y = viewport.unitToSceneY((12700 - value + 50) / 100.0);
            points.append(QPointF(x, y) * dpr);
        }
        return points;
    }

    void appendCurveMask(const QVector<QPointF> &points, const QColor &color, const QPen &pen,
                         const QVector<quint8> &coverage = {}) {
        auto tiles = EditorStrokeRasterizer::render(points, q->physicalViewportSize(), rasterCamera,
                                                   dpr, pen, coverage);
        for (auto &tile : tiles) {
            const auto span = glyphAtlas.appendFrameMask(std::move(tile.mask),
                                                         rasterCamera + tile.viewportOrigin, color);
            drawList.appendTexture(span, vertices.size());
        }
    }

    QVector<quint8> pitchColumnCoverage(const QList<PitchDisplayInterval> &intervals) const {
        if (intervals.isEmpty())
            return {};
        QVector<quint8> columns(q->physicalViewportSize().width());
        const auto scale = pixelsPerTick() * dpr;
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

    void appendPitchLayer(const QList<DrawCurve *> &curves, const double localStart,
                          const double localEnd, const QColor &color,
                          const QList<PitchDisplayInterval> &hiddenCoverage,
                          const QList<PitchDisplayInterval> &dashedCoverage) {
        if (curves.isEmpty())
            return;
        const auto edgeMargin = 2.0 / pixelsPerTick();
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

    QPointF anchorNodeScenePosition(const AnchorNode *node) const {
        return {node->pos() * pixelsPerTick(),
                viewport.unitToSceneY((12700 - node->value() + 50) / 100.0)};
    }

    void appendAnchorStroke(const QList<AnchorNode *> &nodes, const double localStart,
                            const double localEnd, const QColor &color, const bool dashed = false) {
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

            auto sceneX = startTick * pixelsPerTick();
            const auto endSceneX = endTick * pixelsPerTick();
            double step = 2.0;
            double previousY = 0.0;
            bool firstPoint = points.isEmpty();
            while (sceneX <= endSceneX) {
                const auto tick = sceneX / pixelsPerTick();
                const auto value = std::clamp(interpolator.evaluate(tick), 0.0, 12700.0);
                const auto sceneY = viewport.unitToSceneY((12700.0 - value + 50.0) / 100.0);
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
                QPointF(endSceneX, viewport.unitToSceneY((12700.0 - value + 50.0) / 100.0)) * dpr;
            if (points.isEmpty() || QLineF(points.constLast(), endpoint).length() > 0.01)
                points.append(endpoint);
        }

        if (points.size() < 2)
            return;
        appendCurveMask(points, color,
                        QPen(Qt::white, kPitchLineWidth, dashed ? Qt::DashLine : Qt::SolidLine));
    }

    void appendAnchorNode(const AnchorNode *node, const QColor &color, const bool emphasized) {
        const auto center = anchorNodeScenePosition(node) * dpr - rasterCamera;
        const auto extent = qCeil((emphasized ? 6.75 : 2.0) * dpr + 1);
        if (center.x() < -extent || center.y() < -extent ||
            center.x() > q->width() * dpr + extent || center.y() > q->height() * dpr + extent)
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
        const QPoint pixel(qFloor(qreal(subpixel.x()) / phases),
                           qFloor(qreal(subpixel.y()) / phases));
        const auto cell = (subpixel - pixel * phases) * side;
        const auto topLeft = rasterCamera + pixel - QPoint(extent, extent);
        const auto span = glyphAtlas.appendFrameMask(mask, topLeft, color,
                                                     QRect(cell, QSize(side, side)));
        drawList.appendTexture(span, vertices.size());
    }

    void appendAnchorCurve(AnchorCurve *curve, const double localStart, const double localEnd,
                           const QColor &curveColor, const QColor &nodeColor, const bool active,
                           const AnchorEditor::AnchorOverlayState &state) {
        if (!curve)
            return;
        const auto nodes = PitchDisplayStrategy::anchorCurveNodes(curve, state);
        appendAnchorStroke(nodes, localStart, localEnd, curveColor);
        for (auto *node : nodes) {
            const auto selected = active && state.selectedNodes.contains(node);
            const auto hovered = active && node == state.hoveredNode;
            appendAnchorNode(node, selected ? q->anchorSelectedColor() : nodeColor,
                             selected || hovered);
        }
    }

    void appendAnchorPreview(const double localStart, const double localEnd,
                             const AnchorEditor::AnchorOverlayState &state) {
        if (!state.editing || state.dragging || !state.cursorInView)
            return;

        if (state.showMergePreview && state.currentCurve && state.mergeCandidateCurve) {
            auto previewColor = q->anchorPreviewColor();
            previewColor.setAlpha(PitchDisplayStrategy::anchorInteractionPreviewAlpha());
            auto nodes = state.currentCurve->nodes().toList();
            nodes.append(state.mergeCandidateCurve->nodes().toList());
            std::sort(nodes.begin(), nodes.end(),
                      [](const AnchorNode *left, const AnchorNode *right) {
                          return left->pos() < right->pos();
                      });
            appendAnchorStroke(nodes, localStart, localEnd, previewColor, true);
            return;
        }
        if (!state.showPreview || !state.previewCurve)
            return;

        auto previewColor = q->anchorPreviewColor();
        previewColor.setAlpha(PitchDisplayStrategy::anchorPreviewAlpha());
        auto nodes = state.previewCurve->nodes().toList();
        AnchorNode virtualNode(state.previewTick, anchorValueAtSceneY(state.previewScenePos.y()));
        const auto insertion = AnchorEditor::anchorInsertionLayout(nodes, virtualNode.pos());
        if (insertion.index < nodes.size() &&
            nodes.at(insertion.index)->pos() == virtualNode.pos()) {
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

    void appendAnchorDragPreview(const double localStart, const double localEnd,
                                 const AnchorEditor::AnchorOverlayState &state) {
        if (!state.dragging || state.dragNodeInfos.isEmpty())
            return;
        QSet<AnchorCurve *> targets;
        for (const auto &info : state.dragNodeInfos) {
            if (info.targetCurve)
                targets.insert(info.targetCurve);
        }
        auto previewColor = q->anchorPreviewColor();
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

    void appendAnchorSelectionRect(const AnchorEditor::AnchorOverlayState &state) {
        if (!state.selecting)
            return;
        const auto sceneRect = state.selectionSceneRect.normalized();
        auto fill = q->anchorPreviewColor();
        fill.setAlpha(PitchDisplayStrategy::anchorSelectionFillAlpha());
        auto border = q->anchorPreviewColor();
        border.setAlpha(PitchDisplayStrategy::anchorSelectionBorderAlpha());
        appendSelectionBox(sceneRect, fill, border);
    }

    void appendAnchors(const double localStart, const double localEnd) {
        const auto mode = PitchDisplayStrategy::displayModeForEditMode(editMode);
        const auto active = mode == PitchDisplayMode::Anchor;
        auto nodeColor = q->anchorColor();
        auto curveColor = q->anchorCurveColor();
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

    void appendClipMask(const double localStart, const double localEnd, const double sceneTop,
                        const double sceneBottom) {
        const auto color = q->clipRangeOverlayColor();
        const auto clipStart = static_cast<double>(clip->clipStart());
        const auto clipEnd = clipStart + clip->clipLen();
        if (localStart < clipStart) {
            const auto end = std::min(localEnd, clipStart);
            appendLogicalRect(QRectF(localStart * pixelsPerTick(), sceneTop,
                                     (end - localStart) * pixelsPerTick(), sceneBottom - sceneTop),
                              color);
        }
        if (localEnd > clipEnd) {
            const auto start = std::max(localStart, clipEnd);
            appendLogicalRect(QRectF(start * pixelsPerTick(), sceneTop,
                                     (localEnd - start) * pixelsPerTick(), sceneBottom - sceneTop),
                              color);
        }
    }

    void appendSelectionBox(const QRectF &sceneRect, const QColor &fill, const QColor &border) {
        const auto physical = EditorItemGeometry::scaledRect(sceneRect, dpr);
        const auto radius = EditorItemGeometry::adaptiveCornerRadius(physical, 6.0 * dpr);
        const auto offset = roundedRects.size();
        EditorRhiGeometry::appendOutlinedRectQuad(roundedRects, physical, radius, 1.5 * dpr,
                                                  fill, border);
        drawList.appendRoundedRect(offset, roundedRects.size() - offset, vertices.size());
    }

    void appendRubberBand() {
        if (interaction != Interaction::RectSelect)
            return;
        auto sceneRect = QRectF(rubberBandStart, rubberBandEnd).normalized();
        if (editMode == IntervalSelect) {
            sceneRect.setTop(0.0);
            sceneRect.setBottom(sceneHeight());
            appendLogicalRect(sceneRect, q->rubberBandFillColor());
            appendLine(sceneRect.topLeft(), sceneRect.bottomLeft(), 1.5,
                       q->rubberBandBorderColor());
            appendLine(sceneRect.topRight(), sceneRect.bottomRight(), 1.5,
                       q->rubberBandBorderColor());
        } else {
            appendSelectionBox(sceneRect, q->rubberBandFillColor(), q->rubberBandBorderColor());
        }
    }

    void appendSplitPreview() {
        // The split preview state is also driven by the context menu hover
        // preview, so it must not be gated on the split edit mode (mode
        // switches clear the state themselves)
        if (splitPreviewNoteId < 0 || !clip)
            return;
        const auto *note = clip->findNoteById(splitPreviewNoteId);
        if (!note || splitPreviewTick <= note->localStart() ||
            splitPreviewTick >= note->localStart() + note->length()) {
            return;
        }

        constexpr double extensionLength = 8.0;
        constexpr double forkLength = 6.0;
        constexpr double forkAngle = 45.0;
        constexpr double lineWidth = 2.0;
        const auto x = splitPreviewTick * pixelsPerTick();
        const auto noteTop = viewport.unitToSceneY(127 - note->keyIndex());
        const auto lineTop = noteTop - extensionLength;
        const auto lineBottom = noteTop + noteHeight * verticalScale() + extensionLength;
        const auto forkAngleRad = forkAngle * std::numbers::pi / 180.0;
        const auto forkOffsetX = forkLength * std::sin(forkAngleRad);
        const auto forkOffsetY = forkLength * std::cos(forkAngleRad);
        const auto color = q->splitLineColor();

        appendLine({x, lineTop}, {x, lineBottom}, lineWidth, color);
        appendLine({x, lineTop}, {x - forkOffsetX, lineTop - forkOffsetY}, lineWidth, color);
        appendLine({x, lineTop}, {x + forkOffsetX, lineTop - forkOffsetY}, lineWidth, color);
        appendLine({x, lineBottom}, {x - forkOffsetX, lineBottom + forkOffsetY}, lineWidth, color);
        appendLine({x, lineBottom}, {x + forkOffsetX, lineBottom + forkOffsetY}, lineWidth, color);
    }

public:
    PianoRollCanvasItem *q;
    QPointer<SingingClip> clip;
    bool cameraInitialized = false;
    bool viewportPositionPending = false;
    std::optional<QPointF> pendingCenter;
    std::optional<QPointF> pendingScale;
    int trackColorIndex = 0;
    PianoRollEditMode editMode = Select;
    EditorSelectionUtils::OrderedSelectionModel noteSelection;
    Interaction interaction = Interaction::None;
    int interactionNoteId = -1;
    int interactionStart = 0;
    int interactionLength = 0;
    int interactionKey = 60;
    int interactionDeltaTick = 0;
    int interactionDeltaKey = 0;
    int interactionMinimumLength = 1;
    bool interactionMoved = false;
    // A Ctrl drag copies the selected notes: they keep their places and the
    // duplicates follow the pointer.
    bool copyDrag = false;
    // Last modifier state of the note gesture. Edge auto scroll repaints without
    // a pointer event, so it replays this instead of querying the keyboard.
    Qt::KeyboardModifiers dragModifiers;
    // Joint boundary resize (Shift + edge drag): the timeline neighbor sharing the
    // dragged boundary follows it for the whole interaction
    bool jointResizeActive = false;
    int jointNeighborId = -1;
    quint64 noteEditSessionId = 0;
    double mouseDownTick = 0.0;
    int mouseDownKey = 60;
    int drawStart = 0;
    int drawEnd = 0;
    int drawKey = 60;
    int sceneLengthExtension = 0;
    int hoveredKey = -1;
    // Whether the last snapshot drew the handle frame, used to schedule one more
    // repaint when the precise pointer clears the touch affordance
    bool noteHandleFrameShown = false;
    int splitPreviewNoteId = -1;
    int splitPreviewTick = 0;
    QPointF rubberBandStart;
    QPointF rubberBandEnd;
    QList<int> rubberBandBaseSelection;
    QList<PastePreviewNote> pastePreviewNotes;
    DrawCurveEditUtils::StrokeMode pitchEditType = DrawCurveEditUtils::StrokeMode::None;
    Qt::MouseButton pitchStrokeButton = Qt::NoButton;
    bool pitchMouseMoved = false;
    quint64 pitchEditSessionId = 0;
    QPoint pitchMouseDownPos;
    QPoint pitchPreviousPos;
    QList<DrawCurve *> pitchPreviewCurves;
    DrawCurveEditUtils::StrokeState pitchDrawStroke;
    DrawCurveEditUtils::GeneratedCurveSnapshot pitchTraceSource;
    PitchDisplayStrategy::MergedCurveCache mergedPitchCurveCache;
    CurveTransform::Session pitchTransform;
    CurveTransform::PitchContext pitchTransformContext;
    bool pitchTransformMouseDown = false;
    bool pitchTransformBoundaryDragging = false;
    bool pitchTransformBoundaryResolved = false;
    bool pitchTransformCommitting = false;
    int pitchTransformBoundaryInitialIndex = -1;
    CurveTransform::Boundary pitchTransformBoundary = CurveTransform::Boundary::None;
    QPointF pitchTransformDragStartViewportPos;
    QVector<double> pitchTransformBoundaryStartPositions;
    int pitchTransformHoveredBoundary = -1;
    bool noteErasing = false;
    QList<int> erasedNoteIds;
    quint64 noteEraseSessionId = 0;
    AnchorEditor::AnchorEditController anchorController;
    quint64 anchorEditSessionId = 0;
    GhostNoteSource ghostNotes;
    GhostNoteLayer ghostLayer;
    EditorViewportController viewport;
    EditorWheelController wheel;
    EditorTouchController *touchController = nullptr;
    EditorPenController *penController = nullptr;
    // Last known pointer position in widget coordinates. Timer-driven auto
    // scroll must read this instead of QCursor::pos(), which does not follow a
    // finger across the glass.
    QPointF lastPointerPosition;
    bool primaryPointerDown = false;
    double playbackPosition = 0.0;
    double lastPlaybackPosition = 0.0;
    bool autoPageTurn = true;
    bool autoPageTurnAvailable = false;
    double dpr = 1.0;
    QPointF rasterCamera, windowPixelOrigin;
    QVector<Vertex> vertices;
    TimelineLineEmitter timelineEmitter;
    EditorGlyphAtlas glyphAtlas;
    std::array<QImage, 2> anchorMasks;
    qreal anchorMaskDpr = 0;
    QVector<EditorRoundedRectVertex> roundedRects;
    EditorRhiDrawList drawList;
    EdgeAutoScroller edgeAutoScroller;
    int noteFontPixelSize = 13;
    QColor whiteKeyColor{38, 40, 44};
    QColor blackKeyColor{31, 33, 37};
    QColor octaveDividerColor{56, 59, 65};
    QColor noteSelectedBorderColor{255, 255, 255};
    QColor noteHandleFillColor{255, 255, 255};
    QColor noteHandleBorderColor{31, 0, 0, 0};
    QColor noteHandleGripColor{64, 0, 0, 0};
    QColor pronunciationTextColor{200, 200, 200};
    QColor clipRangeOverlayColor{0, 0, 0, 90};
    QColor paramOriginalCurveColor{120, 170, 210, 180};
    QColor paramEditedCurveColor{90, 205, 180, 210};
    QColor anchorColor{220, 220, 220};
    QColor anchorSelectedColor{255, 205, 80};
    QColor anchorCurveColor{220, 220, 220};
    QColor anchorPreviewColor{120, 180, 255};
    QColor splitLineColor{255, 100, 100};
    QColor barLineColor{86, 90, 98};
    QColor beatLineColor{62, 66, 73};
    QColor commonLineColor{47, 50, 56};
    QColor playPosIndicatorColor{200, 200, 200};
    QColor lastPlayPosIndicatorColor{160, 160, 160};
    QColor rubberBandBorderColor{155, 186, 255, 200};
    QColor rubberBandFillColor{155, 186, 255, 64};
    QuickInlineTextEdit *inlineEditor = nullptr;
    std::unique_ptr<NoteLyricToolTipController> lyricToolTip;
    std::unique_ptr<NoteErrorToolTipController> errorToolTip;
    QImage noteErrorMarkIcon;
    int noteErrorMarkIconPhysicalSize = 0;
    InlineEditField inlineEditField = InlineEditField::None;
    int inlineEditingNoteId = -1;
};

PianoRollCanvasItem::PianoRollCanvasItem(QQuickItem *parent)
    : EditorCanvasItem(parent), m_context(SingletonRegistry::current()) {
    ObjectContext::bind(this);
    d = std::make_unique<Private>(this);
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);
    setFocusPolicy(Qt::StrongFocus);
    d->touchController = new EditorTouchController(this, this);
    d->penController = new EditorPenController(this, this);

    d->initializeInlineEditor();
    d->initializeLyricToolTip();
    applyTheme();
    ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                           &PianoRollCanvasItem::applyTheme);
    auto &engine = sharedEditorQmlEngine();
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this,
            [this] { setCanvasFont(QGuiApplication::font()); });
    connect(&engine, &EditorQmlEngine::languageChanged, this, [this] {
        emit accessibleContentChanged();
        requestSnapshot();
    });
    watchWindow(window());

    ObjectContext::connect(appStatus, &AppStatus::pianoRollQuantizeChanged, this,
                           [this] { d->scheduleSnapshot(); });
    ObjectContext::connect(appStatus, &AppStatus::noteSelectionChanged, this,
                           [this](const QList<int> &selection) {
                               d->noteSelection.synchronize(selection);
                               emit accessibleContentChanged();
                               d->scheduleSnapshot();
                           });
    d->noteSelection.synchronize(appStatus->selectedNotes.get());
    ObjectContext::connect(appModel, &AppModel::timelineChanged, this, [this] {
        emit accessibleContentChanged();
        if (d->pitchTransformEnabled()) {
            d->cancelPitchTransform();
            d->pitchTransformContext.invalidate();
            d->reloadPitchTransformSource();
        }
        d->updateAutoPageTurnAvailability();
        d->scheduleSnapshot();
    });
    // Ctrl pressed or released mid-gesture has to reach the preview even when
    // the canvas does not hold the keyboard focus.
    m_modifierWatcher =
        new EditorModifierWatcher(this, [this](const Qt::KeyboardModifiers modifiers) {
            const SingletonRegistry::Scope scope(m_context);
            d->onModifierChange(modifiers);
        });
    m_modifierWatcher->setEnabled(true);
    QAccessible::installActivationObserver(this);
    accessibilityActiveChanged(QAccessible::isActive());
    createScrollBars().bind(*this);
}

PianoRollCanvasItem::~PianoRollCanvasItem() {
    QAccessible::removeActivationObserver(this);
    const SingletonRegistry::Scope scope(m_context);
    watchWindow(nullptr);
    m_modifierWatcher->setEnabled(false);
    d->inlineEditor->cancel();
    d->discardNoteInteraction();
    d->finishNoteErase(EditSessionEndReason::Discard);
    d->cancelPitchEdit(false);
    d->cancelPitchTransform(false);
    d->anchorController.cancel();
    d.reset();
}

void PianoRollCanvasItem::accessibilityActiveChanged(bool active) {
    if (!active)
        return;
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this] { accessibilityActiveChanged(true); }, Qt::QueuedConnection);
        return;
    }
    if (m_accessibility)
        return;
    auto *engine = qmlEngine(this);
    if (!engine)
        engine = &sharedEditorQmlEngine();
    QQmlComponent component(engine, QUrl(QStringLiteral("qrc:/ui/PianoRollAccessibility.qml")));
    m_accessibility = component.createWithInitialProperties(
        {{"canvas", QVariant::fromValue<QQuickItem *>(this)}});
    if (m_accessibility)
        m_accessibility->setParent(this);
    else
        qWarning().noquote() << component.errorString();
}

QString PianoRollCanvasItem::accessibleLabel() const {
    return d && d->clip && !d->clip->name().isEmpty() ? tr("Piano roll, %1").arg(d->clip->name())
                                                      : tr("Piano roll");
}

QString PianoRollCanvasItem::accessibleDescription() const {
    if (!d || !d->clip)
        return tr("No singing clip selected");
    const SingletonRegistry::Scope scope(m_context);
    const Note *selected = nullptr;
    int count = 0;
    for (const auto id : appStatus->selectedNotes.get()) {
        if (const auto *note = d->clip->findNoteById(id)) {
            selected = note;
            ++count;
        }
    }
    if (!selected)
        return tr("%n note(s)", nullptr, d->clip->notes().count());
    if (count > 1)
        return tr("%n selected note(s)", nullptr, count);
    const auto pitch = PianoPaintUtils::noteName(selected->keyIndex());
    const auto position =
        appModel->timeline().getBarBeatTickTime(d->clip->start() + selected->localStart());
    const auto pronunciation = selected->pronunciation().result();
    if (!pronunciation.isEmpty() && pronunciation != selected->lyric())
        return tr("%1, %2, pronounced %3, at %4").arg(pitch, selected->lyric(), pronunciation, position);
    return tr("%1, %2, at %3").arg(pitch, selected->lyric(), position);
}

void PianoRollCanvasItem::setDataContext(SingingClip *clip) {
    const SingletonRegistry::Scope scope(m_context);
    d->setDataContext(clip);
}

void PianoRollCanvasItem::setTrackColorIndex(const int index) {
    d->setTrackColorIndex(index);
}

double PianoRollCanvasItem::startTick() const {
    return d->startTick();
}

double PianoRollCanvasItem::endTick() const {
    return d->endTick();
}

double PianoRollCanvasItem::topKeyIndex() const {
    return d->topKeyIndex();
}

double PianoRollCanvasItem::bottomKeyIndex() const {
    return d->bottomKeyIndex();
}

double PianoRollCanvasItem::centerKeyIndex() const {
    return d->centerKeyIndex();
}

double PianoRollCanvasItem::scaleX() const {
    return d->horizontalScale();
}

double PianoRollCanvasItem::scaleY() const {
    return d->verticalScale();
}

int PianoRollCanvasItem::horizontalBarValue() const {
    return d->horizontalBarValue();
}

PianoRollViewState PianoRollCanvasItem::viewState() const {
    const auto center =
        d->pendingCenter.value_or(QPointF((startTick() + endTick()) * 0.5, centerKeyIndex()));
    const auto scale = d->pendingScale.value_or(QPointF(scaleX(), scaleY()));
    return {center.x(), center.y(), scale.x(), scale.y(), d->editMode};
}

bool PianoRollCanvasItem::centerAt(const double tick, const double keyIndex) {
    return d->centerAt(tick, keyIndex);
}

bool PianoRollCanvasItem::setViewScale(const double horizontalScale, const double verticalScale) {
    return d->setViewScale(horizontalScale, verticalScale);
}

HistoryFocusVisibility PianoRollCanvasItem::focusVisibility(const HistoryFocus &focus) const {
    return d->focusVisibility(focus);
}

bool PianoRollCanvasItem::revealFocus(const HistoryFocus &focus, const bool animated) {
    return d->revealFocus(focus, animated);
}

void PianoRollCanvasItem::stopTouchViewportAnimation() {
    d->wheel.stop();
    d->viewport.stopAnimation();
}

void PianoRollCanvasItem::panTouchViewportBy(const QPointF &deltaPixels) {
    // The content follows the finger, so the scroll offset moves the other way.
    d->viewport.scrollBy(-deltaPixels);
}

void PianoRollCanvasItem::zoomTouchViewportBy(const double horizontalFactor,
                                             const double verticalFactor, const QPointF &anchor) {
    const auto horizontal =
        d->viewport.boundedScale(Qt::Horizontal, d->viewport.horizontalScale() * horizontalFactor);
    const auto vertical =
        d->viewport.boundedScale(Qt::Vertical, d->viewport.verticalScale() * verticalFactor);
    d->viewport.setScale(horizontal, vertical, anchor);
}

EditorTouchTarget::ContentHit
    PianoRollCanvasItem::touchContentAt(const QPointF &viewportPosition) const {
    if (!d->clip)
        return ContentHit::None;
    // Under the affordance, the left/right bands of the note wearing the ring are
    // its exclusive grab targets: if the content test lands on a neighbour
    // covering the band (its body or pronunciation label) first, the one-finger
    // drag is judged Unselected and degrades into a pan. A band hit is always the
    // exactly-selected note, so report it as draggable straight away.
    // The incoming contact owns this hit even if a precise pointer cleared the
    // ring between contacts. The synthetic press latches its visible state.
    if (const auto *framed = d->framedNote(true);
        framed &&
        NoteHandleGeometry::sideBandContains(d->noteViewportRect(framed), viewportPosition))
        return ContentHit::Selected;
    const auto *note = d->noteForSelectionAt(viewportPosition);
    if (!note)
        return ContentHit::None;
    // An explicitly picked tool owns every note it can reach, the same way it
    // owns the blank canvas. Only plain Select makes a finger select a note
    // before it may move or resize it, which is what keeps a scrolling finger
    // from dragging whatever note it happened to land on.
    if (d->editMode != Select)
        return ContentHit::Selected;
    return appStatus->selectedNotes.get().contains(note->id()) ? ContentHit::Selected
                                                               : ContentHit::Unselected;
}

EditorTouchTarget::BlankDragAction PianoRollCanvasItem::touchBlankDragAction() const {
    // An explicitly picked tool always wins: draw, erase, split, interval
    // select and every pitch tool keep meaning exactly what they mean with a
    // mouse. Plain Select owns no blank canvas, so a finger scrolls there, and
    // creating a note needs the draw tool just like it does with a mouse.
    if (!d->clip || d->editMode == Select)
        return BlankDragAction::Pan;
    return BlankDragAction::SyntheticMouse;
}

bool PianoRollCanvasItem::touchFingerEdits() const {
    // Mirrors the legacy backend. Only the pitch tools hand the finger over to
    // navigation when the setting is off: Select already scrolls the blank
    // canvas and selects with a tap, and the note tools exist to be dragged.
    // Read per gesture, so the setting takes effect on the next one.
    if (!d->clip || !EditorViewGlobal::isPitchEditMode(d->editMode))
        return true;
    return appOptions->general()->drawParamWithFinger;
}

void PianoRollCanvasItem::cancelTouchPointerInteraction() {
    d->abortPointerInteractions();
}

bool PianoRollCanvasItem::touchRelayTextBegin(const QPointF &viewportPosition) {
    if (!d->inlineEditor || !d->inlineEditor->isEditing())
        return false;
    if (!inlineEditorContains(viewportPosition))
        return false;
    return d->inlineEditor->relayTouchBegin(mapToGlobal(viewportPosition));
}

void PianoRollCanvasItem::touchRelayTextMove(const QPointF &viewportPosition) {
    if (d->inlineEditor)
        d->inlineEditor->relayTouchMove(mapToGlobal(viewportPosition));
}

void PianoRollCanvasItem::touchRelayTextEnd(const QPointF &viewportPosition) {
    if (d->inlineEditor)
        d->inlineEditor->relayTouchEnd(mapToGlobal(viewportPosition));
}

void PianoRollCanvasItem::touchRelayTextCancel() {
    if (d->inlineEditor)
        d->inlineEditor->relayTouchCancel();
}

EditorPenEraser PianoRollCanvasItem::penEraserAction() const {
    // Mirrors the legacy piano roll: nothing to erase without a clip.
    if (!d->clip)
        return EditorPenEraser::Unsupported;
    return EditorPenPolicy::pianoRoll(d->editMode);
}

void PianoRollCanvasItem::setEditMode(const PianoRollEditMode mode) {
    d->hideHoverToolTips();
    if (d->editMode != mode) {
        setCursor(Qt::ArrowCursor);
        d->disarmEdgeAutoScroll();
        d->discardNoteInteraction();
        d->finishNoteErase(EditSessionEndReason::Discard);
        d->finishInlineEditing();
        d->cancelPitchEdit();
        d->cancelPitchTransform();
        if (d->editMode == EditPitchAnchor)
            d->anchorController.setEditActive(false);
        if (d->editMode == SplitNote)
            d->clearSplitPreview();
        if (mode == EditPitchAnchor) {
            d->loadAnchorCurvesFromModel();
            d->anchorController.setEditActive(true);
        }
    }
    d->editMode = mode;
    if (mode == ModulatePitch)
        d->reloadPitchTransformSource();
    d->scheduleSnapshot();
}

void PianoRollCanvasItem::onWheelHorScale(QWheelEvent *event) {
    d->horizontalScale(event);
}

void PianoRollCanvasItem::onWheelVerScale(QWheelEvent *event) {
    d->verticalScale(event);
}

void PianoRollCanvasItem::onWheelHorScroll(QWheelEvent *event) {
    d->horizontalScroll(event);
}

void PianoRollCanvasItem::onWheelVerScroll(QWheelEvent *event) {
    d->verticalScroll(event);
}

void PianoRollCanvasItem::setHorizontalBarValue(const int value) {
    d->setHorizontalBarValue(value);
}

void PianoRollCanvasItem::setAutoPageTurn(const bool enabled) {
    d->setAutoPageTurn(enabled);
}

void PianoRollCanvasItem::setPlaybackPosition(const double tick) {
    d->setPlaybackPosition(tick);
}

void PianoRollCanvasItem::setLastPlaybackPosition(const double tick) {
    d->lastPlaybackPosition = tick;
    d->scheduleSnapshot();
}

bool PianoRollCanvasItem::presented() const {
    return m_presentationEnabled && quickItemWindowVisible(this);
}

bool PianoRollCanvasItem::inlineEditorContains(const QPointF &position) const {
    return d && d->inlineEditor && d->inlineEditor->contains(mapToGlobal(position));
}

QSizeF PianoRollCanvasItem::scrollContentSize() const {
    return d->scrollContentSize();
}

QPointF PianoRollCanvasItem::scrollOffset() const {
    return d->viewport.offset();
}

QSizeF PianoRollCanvasItem::scrollSteps() const {
    return {qreal(std::max(1, qFloor(width() / 10.0))),
            std::max(1.0, noteHeight * d->verticalScale())};
}

void PianoRollCanvasItem::setScrollOffset(const QPointF &offset) {
    const SingletonRegistry::Scope scope(m_context);
    d->wheel.stop();
    d->viewport.setOffset(offset);
}

bool PianoRollCanvasItem::routePointerInput(QEvent *event) {
    if (!d || !d->penController)
        return false;
    const SingletonRegistry::Scope scope(m_context);
    if (d->penController->handleEvent(event) || d->touchController->handleEvent(event) ||
        d->wheel.handleTouchpadEvent(event))
        return true;
    if (d->clip && event->type() == QEvent::NativeGesture &&
        d->wheel.handleNativeGesture(static_cast<QNativeGestureEvent *>(event))) {
        event->accept();
        return true;
    }
    return false;
}

bool PianoRollCanvasItem::event(QEvent *event) {
    if (!d || !d->penController)
        return EditorCanvasItem::event(event);
    const SingletonRegistry::Scope scope(m_context);
    const auto type = event->type();
    if (type == QEvent::HoverMove || type == QEvent::HoverEnter || type == QEvent::HoverLeave ||
        (type == QEvent::MouseMove && static_cast<QMouseEvent *>(event)->buttons() == Qt::NoButton)) {
        // A scene update can report the stationary system cursor during a grabbed drag.
        if (d->primaryPointerDown || d->pitchEditing() || d->touchController->isGestureActive() ||
            d->penController->isStrokeActive()) {
            event->accept();
            return true;
        }
    }
    if (routePointerInput(event))
        return true;
    if (d->clip && d->editMode == EditPitchAnchor && event->type() == QEvent::ShortcutOverride &&
        AnchorEditor::AnchorEditController::handlesKey(static_cast<QKeyEvent *>(event)->key())) {
        event->accept();
        return true;
    }
    if (event->type() == QEvent::WindowDeactivate)
        interruptNavigation();
    if (event->type() == QEvent::ContextMenu)
        return showContextMenu(static_cast<QContextMenuEvent *>(event));
    return EditorCanvasItem::event(event);
}

void PianoRollCanvasItem::interruptNavigation() {
    if (!d || !d->penController)
        return;
    const SingletonRegistry::Scope scope(m_context);
    d->touchController->cancel();
    d->penController->interrupt();
    d->wheel.cancelGesture();
    d->viewport.stopAnimation();
    d->abortPointerInteractions();
}

void PianoRollCanvasItem::watchWindow(QQuickWindow *quick) {
    disconnect(m_visibility);
    disconnect(m_activation);
    if (m_watchedWindow)
        m_watchedWindow->removeEventFilter(this);
    m_watchedWindow = quick;
    if (!quick)
        return;
    quick->installEventFilter(this);
    if (auto *display = quickItemWindow(this)) {
        m_visibility =
            ObjectContext::connect(display, &QWindow::visibleChanged, this, [this](bool visible) {
                if (visible && presented())
                    d->show();
                else if (!visible) {
                    d->inlineEditor->cancel();
                    interruptNavigation();
                }
            });
        m_activation =
            ObjectContext::connect(display, &QWindow::activeChanged, this, [this, display] {
                if (!display->isActive())
                    interruptNavigation();
            });
    }
}

bool PianoRollCanvasItem::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_watchedWindow && d && d->penController) {
        if (m_presentationEnabled &&
            (handleScrollBarEvent(event) || d->penController->handleWindowTablet(*this, event)))
            return true;
    }
    return EditorCanvasItem::eventFilter(watched, event);
}

void PianoRollCanvasItem::setPresentationEnabled(bool enabled) {
    const SingletonRegistry::Scope scope(m_context);
    m_presentationEnabled = enabled;
    if (enabled) {
        watchWindow(window());
        if (presented())
            d->show();
        requestSnapshot();
    } else {
        d->inlineEditor->cancel();
        interruptNavigation();
    }
    d->updateAutoPageTurnAvailability();
}

void PianoRollCanvasItem::itemChange(ItemChange change, const ItemChangeData &data) {
    EditorCanvasItem::itemChange(change, data);
    if (!d || !d->inlineEditor)
        return;
    const SingletonRegistry::Scope scope(m_context);
    if (change == ItemSceneChange) {
        d->inlineEditor->cancel();
        interruptNavigation();
        watchWindow(data.window);
        if (presented())
            d->show();
    } else if (change == ItemVisibleHasChanged) {
        if (data.boolValue && presented())
            d->show();
        else if (!data.boolValue) {
            d->inlineEditor->cancel();
            interruptNavigation();
        }
    } else if (change == ItemDevicePixelRatioHasChanged) {
        d->glyphAtlas.clear();
        requestSnapshot();
    } else if (change == ItemTransformHasChanged) {
        requestSnapshot();
    }
}

void PianoRollCanvasItem::geometryChange(const QRectF &next, const QRectF &previous) {
    EditorCanvasItem::geometryChange(next, previous);
    if (d && d->inlineEditor && next.size() != previous.size()) {
        const SingletonRegistry::Scope scope(m_context);
        d->resize();
    }
}

void PianoRollCanvasItem::updatePolish() {
    const SingletonRegistry::Scope scope(m_context);
    EditorCanvasItem::updatePolish();
}

void PianoRollCanvasItem::mouseUngrabEvent() {
    // Quick also releases the grab after an ordinary click. An anchor curve
    // can span several clicks, so a completed click leaves its preview open.
    if (d && (d->primaryPointerDown || d->interaction != Private::Interaction::None ||
              d->pitchEditing() || d->pitchTransformMouseDown || d->noteErasing))
        d->abortPointerInteractions();
    EditorCanvasItem::mouseUngrabEvent();
}

void PianoRollCanvasItem::wheelEvent(QWheelEvent *event) {
    d->hideHoverToolTips();
    if (!d->wheel.handleWheel(event))
        EditorCanvasItem::wheelEvent(event);
}

void PianoRollCanvasItem::mousePressEvent(QMouseEvent *event) {
    d->lastPointerPosition = event->position();
    d->wheel.stop();
    forceActiveFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::LeftButton) {
        d->primaryPointerDown = true;
        d->prepareEdgeAutoScroll(event->position());
    }
    d->mousePress(event);
    event->accept();
}

void PianoRollCanvasItem::mouseMoveEvent(QMouseEvent *event) {
    d->lastPointerPosition = event->position();
    d->mouseMove(event);
    d->updateEdgeAutoScrollState(event->position());
    event->accept();
}

void PianoRollCanvasItem::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton)
        d->primaryPointerDown = false;
    d->lastPointerPosition = event->position();
    d->mouseRelease(event);
    d->disarmEdgeAutoScroll();
    event->accept();
}

void PianoRollCanvasItem::mouseDoubleClickEvent(QMouseEvent *event) {
    d->lastPointerPosition = event->position();
    d->hideHoverToolTips();
    if (d->clip && d->editMode == EditPitchAnchor && event->button() == Qt::LeftButton) {
        d->primaryPointerDown = true;
        forceActiveFocus(Qt::MouseFocusReason);
        d->prepareEdgeAutoScroll(event->position());
        d->anchorController.doubleClickAt(d->scenePositionAt(event->position()), event->button());
        event->accept();
        return;
    }
    const auto supportsInlineEditing =
        d->editMode == Select || d->editMode == IntervalSelect || d->editMode == DrawNote;
    if (d->clip && supportsInlineEditing && event->button() == Qt::LeftButton) {
        d->primaryPointerDown = false;
        d->interaction = Private::Interaction::None;
        d->interactionNoteId = -1;
        if (auto *note = d->pronunciationAt(event->position())) {
            d->startPronunciationEdit(note);
            event->accept();
            return;
        }
        if (auto *note = d->noteAt(event->position())) {
            d->startLyricEdit(note);
            event->accept();
            return;
        }
        if (d->editMode == Select) {
            d->primaryPointerDown = true;
            d->beginDrawNote(event->position());
            d->prepareEdgeAutoScroll(event->position());
            event->accept();
            return;
        }
    }
    EditorCanvasItem::mouseDoubleClickEvent(event);
}

void PianoRollCanvasItem::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape)
        d->disarmEdgeAutoScroll();
    if (d->editMode == EditPitchAnchor && d->keyPressAnchor(event)) {
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        if (d->pitchTransformActive()) {
            d->cancelPitchTransform();
            event->accept();
            return;
        }
        if (d->noteErasing) {
            d->finishNoteErase(EditSessionEndReason::Discard);
            event->accept();
            return;
        }
        if (d->pitchEditing()) {
            d->cancelPitchEdit();
            event->accept();
            return;
        }
        d->discardNoteInteraction();
        event->accept();
        return;
    }
    EditorCanvasItem::keyPressEvent(event);
}

void PianoRollCanvasItem::hoverEnterEvent(QHoverEvent *event) {
    hoverMoveEvent(event);
}

void PianoRollCanvasItem::hoverMoveEvent(QHoverEvent *event) {
    if (d->primaryPointerDown || d->pitchEditing() || d->touchController->isGestureActive()) {
        event->accept();
        return;
    }
    const auto point = event->position();
    QMouseEvent move(QEvent::MouseMove, point, mapToScene(point), mapToGlobal(point), Qt::NoButton,
                     Qt::NoButton, event->modifiers(), event->pointingDevice());
    move.setTimestamp(event->timestamp());
    d->lastPointerPosition = point;
    d->mouseMove(&move);
    event->accept();
}

void PianoRollCanvasItem::clearPointerHover() {
    const SingletonRegistry::Scope scope(m_context);
    unsetCursor();
    d->setPitchTransformHover(-1);
    d->hideHoverToolTips();
    if (d->hoveredKey >= 0) {
        d->hoveredKey = -1;
        emit keyHoverCleared();
    }
    if (d->editMode == EditPitchAnchor) {
        d->anchorController.hoverLeave();
    }
    if (d->editMode == SplitNote)
        d->clearSplitPreview();
}

void PianoRollCanvasItem::hoverLeaveEvent(QHoverEvent *event) {
    clearPointerHover();
    EditorCanvasItem::hoverLeaveEvent(event);
}

bool PianoRollCanvasItem::showContextMenu(QContextMenuEvent *event) {
    if (!d->clip)
        return false;
    const bool keyboard = event->reason() == QContextMenuEvent::Keyboard;
    const auto position = keyboard ? QPointF(event->pos()) : mapFromGlobal(event->globalPos());
    if (!keyboard && !contains(position)) {
        event->ignore();
        return false;
    }

    if (EditorViewGlobal::isPitchEditMode(d->editMode) && d->editMode != EditPitchAnchor) {
        if (d->pitchTransformEnabled())
            d->cancelPitchTransform();
        event->accept();
        return true;
    }

    PianoRollMenuContext context;
    context.globalPos = event->globalPos();
    context.globalTick = qRound(d->localTickAt(position)) + d->clip->start();
    context.keyIndex = d->keyAt(position);

    if (d->editMode == EditPitchAnchor) {
        AnchorEditor::MenuInfo info;
        if (!d->anchorController.prepareMenu(d->scenePositionAt(position), info)) {
            event->accept();
            return true;
        }
        context.target = PianoRollMenuContext::Target::Anchor;
        context.anchorInterpolationEnabled = info.interpolationEnabled;
        if (info.mixedInterpolation)
            context.anchorMode = PianoRollAnchorMode::Mixed;
        else if (info.interpolation == AnchorNode::Linear)
            context.anchorMode = PianoRollAnchorMode::Linear;
        else if (info.interpolation == AnchorNode::Hermite)
            context.anchorMode = PianoRollAnchorMode::Hermite;
        else
            context.anchorMode = PianoRollAnchorMode::None;
        emit contextMenuRequested(context);
        event->accept();
        return true;
    }

    const auto target = d->noteContextTargetAt(position);
    if (auto *note = target.note) {
        d->updateContextNoteSelection(note);
        context.target = PianoRollMenuContext::Target::Note;
        context.noteId = note->id();
        context.selectedNoteIds = appStatus->selectedNotes.get();
        context.noteLanguage = note->language();
        context.phonemeEditorEnabled =
            context.selectedNoteIds.size() == 1 && note->canEditPhonemes();
        // Right-click on the pronunciation strip opens the quick-switch menu.
        context.pronunciationTarget = target.pronunciation;
    } else {
        context.target = PianoRollMenuContext::Target::Background;
    }
    emit contextMenuRequested(context);
    event->accept();
    return true;
}

void PianoRollCanvasItem::showPianoRollPastePreview(const PianoRollPastePreviewData &data,
                                                   const int globalTick) {
    d->setPastePreview(data, globalTick);
}

void PianoRollCanvasItem::clearPianoRollPastePreview() {
    d->clearPastePreview();
}

void PianoRollCanvasItem::showPianoRollSplitPreview(const int noteId, const int globalTick) {
    d->showSplitPreview(noteId, globalTick);
}

void PianoRollCanvasItem::clearPianoRollSplitPreview() {
    d->clearSplitPreview();
}

void PianoRollCanvasItem::setSelectedAnchorInterpolation(const PianoRollAnchorMode mode) {
    if (mode == PianoRollAnchorMode::Linear)
        d->anchorController.setSelectedInterpolation(AnchorNode::Linear);
    else if (mode == PianoRollAnchorMode::Hermite)
        d->anchorController.setSelectedInterpolation(AnchorNode::Hermite);
}

void PianoRollCanvasItem::deleteSelectedAnchors() {
    d->anchorController.deleteSelectedNodes();
}

void PianoRollCanvasItem::rebuildSnapshot(EditorRhiFrameData &frame) {
    d->rebuildSnapshot(frame);
}

void PianoRollCanvasItem::appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const {
    d->appendPlaybackOverlay(rects);
}



void PianoRollCanvasItem::notifyViewportChanged() {
    d->updateScrollBars();
    emit timeRangeChanged(startTick(), endTick());
    emit keyRangeChanged(topKeyIndex(), bottomKeyIndex());
    emit scaleChanged(scaleX(), scaleY());
    emit horizontalBarValueChanged(horizontalBarValue());
    d->updateAutoPageTurnAvailability();
}

void PianoRollCanvasItem::applyTheme() {
    const auto *theme = ThemeManager::instance();
    const auto load = [theme](QColor &target, const QString &token) {
        const auto value = theme->semanticColor(token);
        if (value.isValid())
            target = value;
    };
    load(d->whiteKeyColor, QStringLiteral("editor.canvasAlternate"));
    load(d->blackKeyColor, QStringLiteral("piano.roll.blackRow"));
    load(d->octaveDividerColor, QStringLiteral("piano.roll.octaveDivider"));
    load(d->noteSelectedBorderColor, QStringLiteral("piano.roll.noteSelectedBorder"));
    load(d->noteHandleFillColor, QStringLiteral("piano.roll.noteHandle.fill"));
    load(d->noteHandleBorderColor, QStringLiteral("piano.roll.noteHandle.border"));
    load(d->noteHandleGripColor, QStringLiteral("piano.roll.noteHandle.grip"));
    load(d->pronunciationTextColor, QStringLiteral("piano.roll.pronunciation"));
    load(d->clipRangeOverlayColor, QStringLiteral("piano.roll.overlay"));
    load(d->paramOriginalCurveColor, QStringLiteral("curve.original"));
    load(d->paramEditedCurveColor, QStringLiteral("curve.edited"));
    load(d->paramEditedCurveColor, QStringLiteral("pitch.curveEdited"));
    load(d->barLineColor, QStringLiteral("editor.grid.bar"));
    load(d->beatLineColor, QStringLiteral("editor.grid.beat"));
    load(d->commonLineColor, QStringLiteral("editor.grid.subdivision"));
    load(d->playPosIndicatorColor, QStringLiteral("editor.playhead"));
    load(d->lastPlayPosIndicatorColor, QStringLiteral("editor.lastPlayhead"));
    load(d->rubberBandBorderColor, QStringLiteral("editor.selection.border"));
    load(d->rubberBandFillColor, QStringLiteral("editor.selection.fill"));
    load(d->anchorColor, QStringLiteral("curve.anchor"));
    load(d->anchorSelectedColor, QStringLiteral("curve.anchorSelected"));
    load(d->anchorCurveColor, QStringLiteral("curve.anchor"));
    load(d->anchorPreviewColor, QStringLiteral("curve.anchorSelected"));
    load(d->splitLineColor, QStringLiteral("editor.splitLine"));
    d->ghostLayer.markDirty();
    requestSnapshot();
}

int PianoRollCanvasItem::noteFontPixelSize() const {
    return d->noteFontPixelSize;
}

void PianoRollCanvasItem::setNoteFontPixelSize(const int size) {
    if (d->noteFontPixelSize == size)
        return;
    d->hideHoverToolTips();
    d->noteFontPixelSize = size;
    d->glyphAtlas.clear();
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::whiteKeyColor() const {
    return d->whiteKeyColor;
}

void PianoRollCanvasItem::setWhiteKeyColor(const QColor &color) {
    d->whiteKeyColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::blackKeyColor() const {
    return d->blackKeyColor;
}

void PianoRollCanvasItem::setBlackKeyColor(const QColor &color) {
    d->blackKeyColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::octaveDividerColor() const {
    return d->octaveDividerColor;
}

void PianoRollCanvasItem::setOctaveDividerColor(const QColor &color) {
    d->octaveDividerColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::noteSelectedBorderColor() const {
    return d->noteSelectedBorderColor;
}

void PianoRollCanvasItem::setNoteSelectedBorderColor(const QColor &color) {
    d->noteSelectedBorderColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::noteHandleFillColor() const {
    return d->noteHandleFillColor;
}

void PianoRollCanvasItem::setNoteHandleFillColor(const QColor &color) {
    d->noteHandleFillColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::noteHandleBorderColor() const {
    return d->noteHandleBorderColor;
}

void PianoRollCanvasItem::setNoteHandleBorderColor(const QColor &color) {
    d->noteHandleBorderColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::noteHandleGripColor() const {
    return d->noteHandleGripColor;
}

void PianoRollCanvasItem::setNoteHandleGripColor(const QColor &color) {
    d->noteHandleGripColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::pronunciationTextColor() const {
    return d->pronunciationTextColor;
}

void PianoRollCanvasItem::setPronunciationTextColor(const QColor &color) {
    d->pronunciationTextColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::clipRangeOverlayColor() const {
    return d->clipRangeOverlayColor;
}

void PianoRollCanvasItem::setClipRangeOverlayColor(const QColor &color) {
    d->clipRangeOverlayColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::paramOriginalCurveColor() const {
    return d->paramOriginalCurveColor;
}

void PianoRollCanvasItem::setParamOriginalCurveColor(const QColor &color) {
    d->paramOriginalCurveColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::paramEditedCurveColor() const {
    return d->paramEditedCurveColor;
}

void PianoRollCanvasItem::setParamEditedCurveColor(const QColor &color) {
    d->paramEditedCurveColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::anchorColor() const {
    return d->anchorColor;
}

void PianoRollCanvasItem::setAnchorColor(const QColor &color) {
    d->anchorColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::anchorSelectedColor() const {
    return d->anchorSelectedColor;
}

void PianoRollCanvasItem::setAnchorSelectedColor(const QColor &color) {
    d->anchorSelectedColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::anchorCurveColor() const {
    return d->anchorCurveColor;
}

void PianoRollCanvasItem::setAnchorCurveColor(const QColor &color) {
    d->anchorCurveColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::anchorPreviewColor() const {
    return d->anchorPreviewColor;
}

void PianoRollCanvasItem::setAnchorPreviewColor(const QColor &color) {
    d->anchorPreviewColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::splitLineColor() const {
    return d->splitLineColor;
}

void PianoRollCanvasItem::setSplitLineColor(const QColor &color) {
    if (d->splitLineColor == color)
        return;
    d->splitLineColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::barLineColor() const {
    return d->barLineColor;
}

void PianoRollCanvasItem::setBarLineColor(const QColor &color) {
    d->barLineColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::beatLineColor() const {
    return d->beatLineColor;
}

void PianoRollCanvasItem::setBeatLineColor(const QColor &color) {
    d->beatLineColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::commonLineColor() const {
    return d->commonLineColor;
}

void PianoRollCanvasItem::setCommonLineColor(const QColor &color) {
    d->commonLineColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::playPosIndicatorColor() const {
    return d->playPosIndicatorColor;
}

void PianoRollCanvasItem::setPlayPosIndicatorColor(const QColor &color) {
    d->playPosIndicatorColor = color;
    requestFrame();
}

QColor PianoRollCanvasItem::lastPlayPosIndicatorColor() const {
    return d->lastPlayPosIndicatorColor;
}

void PianoRollCanvasItem::setLastPlayPosIndicatorColor(const QColor &color) {
    d->lastPlayPosIndicatorColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::rubberBandBorderColor() const {
    return d->rubberBandBorderColor;
}

void PianoRollCanvasItem::setRubberBandBorderColor(const QColor &color) {
    d->rubberBandBorderColor = color;
    d->scheduleSnapshot();
}

QColor PianoRollCanvasItem::rubberBandFillColor() const {
    return d->rubberBandFillColor;
}

void PianoRollCanvasItem::setRubberBandFillColor(const QColor &color) {
    d->rubberBandFillColor = color;
    d->scheduleSnapshot();
}
