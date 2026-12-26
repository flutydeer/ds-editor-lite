#include "PianoRollController.h"
#include "PianoRollCanvasItem.h"
#include "NoteAdjacencyUtils.h"
#include "PianoRollCoord.h"
#include "Controller/PlaybackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Views/Common/AutoPageTurnUtils.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include <lite/Support/ObjectContext.h>
#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorTouchController.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <QGuiApplication>
#include <QStyleHints>
#include <QMouseEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace ClipEditorGlobal;
using Interaction = PianoRollNoteEditor::Interaction;

PianoRollController::PianoRollController(PianoRollCanvasItem *item)
    : scene(item), pitch(scene), notes(scene), text(scene, notes), renderer(scene, notes, pitch),
      pageTurnAnimator(&scene.viewport),
      wheel(&scene.viewport, item, item) {
    ObjectContext::connect(&scene.viewport, &EditorViewportController::viewportChanged,
                           scene.canvas, [this] {
                               text.hideHoverToolTips();
                               scene.canvas->notifyViewportChanged();
                               scene.scheduleSnapshot();
                           });
    ObjectContext::connect(&edgeAutoScroller, &EdgeAutoScroller::frame, scene.canvas,
                           [this](const double dtMs) { onEdgeAutoScrollFrame(dtMs); });
    pageTurnAnimator.setMode(appOptions->appearance()->autoPageTurnAnimation);
    pageTurnAnimator.setRatioPercent(appOptions->appearance()->autoPageTurnRatioPercent);
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, scene.canvas,
                           [this](const AppOptionsGlobal::Option option) {
                               if (option != AppOptionsGlobal::Appearance &&
                                   option != AppOptionsGlobal::All)
                                   return;
                               pageTurnAnimator.setMode(
                                   appOptions->appearance()->autoPageTurnAnimation);
                               pageTurnAnimator.setRatioPercent(
                                   appOptions->appearance()->autoPageTurnRatioPercent);
                           });
}

void PianoRollController::updateScrollBars() const {
    emit scene.canvas->scrollMetricsChanged();
}

void PianoRollController::setDataContext(SingingClip *newClip) {
    if (scene.clip == newClip && scene.clip)
        return;
    if (text.inlineEditor->isEditing())
        text.inlineEditor->cancel();
    text.hideHoverToolTips();
    wheel.stop();
    scene.viewport.stopAnimation();
    pageTurnAnimator.reset();
    disarmEdgeAutoScroll();
    notes.resetForClip();
    pitch.resetForClip();
    if (scene.clip)
        QObject::disconnect(scene.clip, nullptr, scene.canvas, nullptr);

    scene.clip = newClip;
    viewportPositionPending = scene.clip != nullptr;
    pendingCenter.reset();
    pendingScale.reset();
    scene.sceneLengthExtension = 0;
    scene.viewport.setContentTickRange(0.0, scene.effectiveSceneLength());
    if (scene.clip) {
        ObjectContext::connect(scene.clip.data(), &QObject::destroyed, scene.canvas,
                               [this] { setDataContext(nullptr); });
        ObjectContext::connect(scene.clip.data(), &SingingClip::noteChanged, scene.canvas, [this] {
            text.hideHoverToolTips();
            emit scene.canvas->accessibleContentChanged();
            if (text.inlineEditor && text.inlineEditor->isEditing() &&
                !scene.clip->findNoteById(scene.inlineEditingNoteId)) {
                text.inlineEditor->cancel();
            }
            pitch.sourceChanged();
            scene.scheduleSnapshot();
        });
        ObjectContext::connect(scene.clip.data(), &SingingClip::paramChanged, scene.canvas,
                               [this](const ParamInfo::Name name, Param::Type) {
                                   if (name == ParamInfo::Pitch) {
                                       pitch.parameterChanged();
                                       scene.scheduleSnapshot();
                                   }
                               });
        ObjectContext::connect(
            scene.clip.data(), &SingingClip::propertyChanged, scene.canvas, [this] {
                emit scene.canvas->accessibleContentChanged();
                scene.viewport.setContentTickRange(0.0, scene.effectiveSceneLength());
                pitch.sourceChanged();
                scene.canvas->notifyViewportChanged();
                scene.scheduleSnapshot();
            });
        ObjectContext::connect(
            scene.clip.data(), &SingingClip::noteInferenceErrorsChanged, scene.canvas, [this] {
                if (hoveredKey >= 0 && !primaryPointerDown && !pitch.pitchEditing() &&
                    scene.canvas->presented() && !text.inlineEditor->isEditing())
                    text.updateHoverToolTips(scene.lastPointerPosition);
                else
                    text.hideHoverToolTips();
                scene.scheduleSnapshot();
            });
    }
    renderer.setHostClip(scene.clip);
    pitch.loadAnchorCurvesFromModel();
    pitch.anchorController.setEditActive(scene.editMode == EditPitchAnchor);
    pitch.reloadPitchTransformSource();
    show();
    updateScrollBars();
    updateAutoPageTurnAvailability();
    emit scene.canvas->accessibleContentChanged();
    scene.scheduleSnapshot();
}

int PianoRollController::centeredKeyboardOffset() const {
    return qRound(scene.viewport.maximumOffset(Qt::Vertical) * 0.5);
}

void PianoRollController::initializeCamera() {
    const auto initialViewport = !cameraInitialized;
    const auto previousOffset = scene.viewport.offset();
    const auto scale = pendingScale.value_or(
        initialViewport ? QPointF(1, 1) : QPointF(scene.horizontalScale(), scene.verticalScale()));
    pendingScale.reset();
    scene.viewport.setScale(scale.x(), scale.y(), {});
    auto targetOffset = scene.viewport.offset();
    targetOffset.setX(0.0);
    if (initialViewport)
        targetOffset.setY(centeredKeyboardOffset());
    if (scene.clip->notes().count() > 0) {
        const auto *firstNote = *scene.clip->notes().begin();
        const auto visibleTicks = scene.canvas->width() / scene.pixelsPerTick();
        targetOffset.setX(
            qRound((firstNote->localStart() - visibleTicks * 0.3) * scene.pixelsPerTick()));
        const auto noteCenterY = PianoRollCoord::keyIndexToCenterY(
            firstNote->keyIndex(), noteHeight * scene.verticalScale());
        targetOffset.setY(qRound(noteCenterY - scene.canvas->height() * 0.5));
    }
    cameraInitialized = true;
    if (initialViewport) {
        scene.viewport.setOffset(targetOffset);
        scene.canvas->notifyViewportChanged();
        return;
    }

    scene.viewport.setOffset({targetOffset.x(), previousOffset.y()});
    scene.viewport.setOffset(targetOffset, true);
}

void PianoRollController::resize() {
    text.hideHoverToolTips();
    // The initial split layout can resize an empty clip after its first exposure.
    const bool centered = cameraInitialized && scene.clip && scene.clip->notes().count() == 0 &&
                          scene.viewport.verticalOffset() == centeredKeyboardOffset();
    scene.viewport.setViewportSize(scene.canvas->size());
    if (centered)
        scene.viewport.setOffset(
            {scene.viewport.horizontalOffset(), qreal(centeredKeyboardOffset())});
    show();
}

void PianoRollController::show() {
    if (viewportPositionPending && scene.clip && scene.canvas->presented() &&
        !scene.canvas->size().isEmpty()) {
        viewportPositionPending = false;
        initializeCamera();
        if (pendingCenter) {
            const auto center = *pendingCenter;
            pendingCenter.reset();
            scene.viewport.centerAt(center.x() - scene.clip->start(),
                                    PianoRollCoord::keyIndexToCenterY(center.y(), 1.0));
        }
        updateScrollBars();
        scene.scheduleSnapshot();
    }
}

void PianoRollController::setTrackColorIndex(const int index) {
    scene.trackColorIndex = index;
    scene.scheduleSnapshot();
}

bool PianoRollController::centerAt(const double tick, const double keyIndex) {
    if (!scene.clip || !std::isfinite(tick) || !std::isfinite(keyIndex))
        return false;
    wheel.stop();
    show();
    if (viewportPositionPending) {
        pendingCenter = QPointF(tick, keyIndex);
        return true;
    }
    return scene.viewport.centerAt(tick - scene.clip->start(),
                                   PianoRollCoord::keyIndexToCenterY(keyIndex, 1.0));
}

bool PianoRollController::setViewScale(const double horizontal, const double vertical) {
    if (!std::isfinite(horizontal) || !std::isfinite(vertical) || horizontal <= 0.0 ||
        vertical <= 0.0)
        return false;
    wheel.stop();
    show();
    if (viewportPositionPending) {
        pendingScale = QPointF(horizontal, vertical);
        return true;
    }
    return scene.viewport.setScale(
        horizontal, vertical, QPointF(scene.canvas->width() * 0.5, scene.canvas->height() * 0.5));
}

int PianoRollController::horizontalBarValue() const {
    return qRound(scene.viewport.boundedOffset().x());
}

void PianoRollController::setHorizontalBarValue(const int value) {
    wheel.stop();
    scene.viewport.setOffset({static_cast<double>(value), scene.verticalOffset()});
}

void PianoRollController::setPlaybackPosition(const double tick) {
    scene.playbackPosition = tick;
    handleAutoPageTurn();
    scene.canvas->requestFrame();
}

void PianoRollController::setAutoPageTurn(const bool enabled) {
    autoPageTurn = enabled;
    if (enabled)
        handleAutoPageTurn(true);
}

void PianoRollController::handleAutoPageTurn(const bool justEnabled) {
    const auto &anchorState = pitch.anchorController.state();
    const bool active =
        autoPageTurn && autoPageTurnAvailable && scene.clip && !edgeAutoScroller.isRunning() &&
        appStatus->currentEditObject == AppStatus::EditObjectType::None && !notes.active() &&
        !pitch.pitchEditing() && !anchorState.dragging && !anchorState.selecting;
    pageTurnAnimator.setActive(active);
    if (!active)
        return;
    const bool userNavigating =
        wheel.isHorizontalNavigationActive() ||
        scene.canvas->isHorizontalTouchNavigationActive() ||
        scene.canvas->isHorizontalScrollBarInteracting() ||
        scene.viewport.isOffsetAnimationRunning();
    const bool playbackAdvancing = playbackController->playbackStatus() == PlaybackGlobal::Playing &&
                                   !playbackController->isEngineBuffering();
    pageTurnAnimator.onPlaybackPosition(
        scene.playbackPosition - scene.clip->start(), playbackAdvancing, justEnabled,
        userNavigating);
}

void PianoRollController::updateAutoPageTurnAvailability() {
    const auto available =
        scene.clip && AutoPageTurnUtils::isPageDurationAvailable(
                          appModel->timeline(), scene.startTick(), scene.endTick());
    if (autoPageTurnAvailable != available) {
        autoPageTurnAvailable = available;
        emit scene.canvas->autoPageTurnAvailabilityChanged(available);
    }
}

HistoryFocusVisibility PianoRollController::focusVisibility(const HistoryFocus &focus) const {
    if (!scene.clip || focus.kind != HistoryFocusKind::PianoRollNotes || !focus.isValid())
        return HistoryFocusVisibility::Unavailable;
    if (focus.containerId >= 0 && focus.containerId != scene.clip->id())
        return HistoryFocusVisibility::ContextSwitchRequired;
    QList<int> resolvedIds;
    const auto bounds = scene.focusSceneRect(focus, &resolvedIds);
    if (!resolvedIds.isEmpty()) {
        return scene.viewport.logicalVisibleSceneRect().contains(bounds)
                   ? HistoryFocusVisibility::Visible
                   : HistoryFocusVisibility::ScrollRequired;
    }
    const auto tickOffset = focus.ticksAreLocal ? scene.clip->start() : 0.0;
    const auto logical = scene.viewport.logicalVisibleSceneRect();
    const auto visibleStartTick = scene.clip->start() + scene.viewport.sceneXToTick(logical.left());
    const auto visibleEndTick = scene.clip->start() + scene.viewport.sceneXToTick(logical.right());
    const auto tickVisible = focus.tickStart + tickOffset >= visibleStartTick &&
                             focus.tickEnd + tickOffset <= visibleEndTick;
    const auto topKey = 127.0 - scene.viewport.sceneYToUnit(logical.top());
    const auto bottomKey = 127.0 - scene.viewport.sceneYToUnit(logical.bottom());
    const auto keyVisible = focus.valueStart >= bottomKey && focus.valueEnd <= topKey;
    return tickVisible && keyVisible ? HistoryFocusVisibility::Visible
                                     : HistoryFocusVisibility::ScrollRequired;
}

bool PianoRollController::revealFocus(const HistoryFocus &focus, const bool animated) {
    if (focusVisibility(focus) == HistoryFocusVisibility::Unavailable || !scene.clip)
        return false;
    if (focus.containerId >= 0 && focus.containerId != scene.clip->id())
        return false;
    wheel.stop();
    auto bounds = scene.focusSceneRect(focus);
    if (!bounds.isValid() || bounds.isNull())
        return false;
    constexpr double margin = 24.0;
    const auto viewportSize = scene.viewport.viewportSize();
    const auto availableWidth = std::max(1.0, viewportSize.width() - margin * 2.0);
    const auto availableHeight = std::max(1.0, viewportSize.height() - margin * 2.0);
    auto targetScaleX = scene.horizontalScale();
    auto targetScaleY = scene.verticalScale();
    if (bounds.width() > availableWidth)
        targetScaleX *= availableWidth / bounds.width();
    if (bounds.height() > availableHeight)
        targetScaleY *= availableHeight / bounds.height();
    targetScaleX = scene.viewport.boundedScale(Qt::Horizontal, targetScaleX);
    targetScaleY = scene.viewport.boundedScale(Qt::Vertical, targetScaleY);
    if (!scene.viewport.setScale(
            targetScaleX, targetScaleY,
            QPointF(viewportSize.width() * 0.5, viewportSize.height() * 0.5))) {
        return false;
    }
    bounds = scene.focusSceneRect(focus);
    if (!scene.ensureSceneRectVisible(bounds, margin, margin, animated))
        return false;
    return scene.viewport.logicalVisibleSceneRect().contains(bounds);
}

void PianoRollController::horizontalScale(QWheelEvent *event) {
    if (!scene.clip)
        return;
    wheel.horizontalScale(event);
}

void PianoRollController::verticalScale(QWheelEvent *event) {
    if (!scene.clip)
        return;
    wheel.verticalScale(event);
}

void PianoRollController::horizontalScroll(QWheelEvent *event) {
    wheel.horizontalScroll(event);
}

void PianoRollController::verticalScroll(QWheelEvent *event) {
    wheel.verticalScroll(event);
}

Qt::Orientations PianoRollController::edgeAutoScrollAxes() const {
    if (pitch.anchorController.edgeAutoScrollAxes())
        return Qt::Horizontal | Qt::Vertical;
    return notes.autoScrollAxes();
}

void PianoRollController::prepareEdgeAutoScroll(const QPointF &pressPosition) {
    edgeAutoScroller.prepareDrag(pressPosition);
}

void PianoRollController::disarmEdgeAutoScroll() {
    edgeAutoScroller.stopDrag();
}

void PianoRollController::updateEdgeAutoScrollState(const QPointF &pointerPosition) {
    const auto axes = edgeAutoScrollAxes();
    if (!axes) {
        disarmEdgeAutoScroll();
        return;
    }

    const QRectF viewportRect(QPointF(), scene.canvas->size());
    edgeAutoScroller.setDragAxes(axes);
    edgeAutoScroller.updateDragState(pointerPosition, viewportRect,
                                     QGuiApplication::styleHints()->startDragDistance());
}

void PianoRollController::continueEdgeDragAt(const QPointF &viewportPosition,
                                             const Qt::KeyboardModifiers modifiers) {
    if (scene.editMode == EditPitchAnchor) {
        pitch.anchorController.continueDragAtScene(scene.scenePositionAt(viewportPosition));
        return;
    }
    notes.dragTo(viewportPosition, modifiers);
}

void PianoRollController::onEdgeAutoScrollFrame(const double dtMs) {
    if (!edgeAutoScroller.isDragArmed() || !EditorPointer::isPointerPressed() ||
        !scene.canvas->presented()) {
        disarmEdgeAutoScroll();
        return;
    }

    const auto pointerPosition = scene.lastPointerPosition;
    const QRectF viewportRect(QPointF(), scene.canvas->size());
    const auto step = edgeAutoScroller.computeDragStep(pointerPosition, viewportRect, dtMs);
    if (step.x() > 0 && notes.extendsScene()) {
        const auto maximumOffset = std::max(
            0.0, scene.viewport.tickToSceneX(scene.effectiveSceneLength()) - scene.canvas->width());
        if (scene.viewport.horizontalOffset() >= maximumOffset - 1.0) {
            const auto visibleTicks = std::max(1, qRound(scene.endTick() - scene.startTick()));
            scene.setSceneLengthExtension(scene.sceneLengthExtension + visibleTicks);
        }
    }
    if (!step.isNull())
        scene.viewport.scrollBy(step);
    continueEdgeDragAt(EdgeAutoScroller::clampToRect(pointerPosition, viewportRect),
                       notes.lastModifiers());
    updateEdgeAutoScrollState(pointerPosition);
}

// Nothing else asks for a repaint when the precise pointer clears the touch
// affordance, so schedule the snapshot here on demand
void PianoRollController::syncNoteHandleFrame() {
    if (renderer.showsNoteHandles() != notes.noteHandleFrameVisible())
        scene.scheduleSnapshot();
}

void PianoRollController::updateNoteCursor(const QPointF &viewportPosition,
                                           const Qt::KeyboardModifiers modifiers) {
    // The pen eraser outranks the tool's own cursor while it is in range and
    // this tool has something it could erase. This is the view's half of the
    // hover hint: EditorPenController re-applies the same cursor when the
    // pen changes state without moving (a barrel press mid-hover), but a
    // hover move arrives here and would otherwise put the tool cursor back.
    if (EditorPenController::eraseHintFor(scene.penEraserAction())) {
        scene.canvas->setCursor(EditorPenController::eraseCursor());
        return;
    }
    // The pen is offering an eraser this tool has no use for, so the stroke
    // will be swallowed whole (see EditorPenPolicy). A cursor that promises
    // the tool's own action would be a lie: there is nothing it can do.
    if (EditorPenController::eraseHintRefused(scene.penEraserAction())) {
        scene.canvas->setCursor(Qt::ForbiddenCursor);
        return;
    }
    if (pitch.pitchTransformEnabled()) {
        pitch.updatePitchTransformCursor(viewportPosition);
        return;
    }
    if (!notes.noteEditingEnabled()) {
        scene.canvas->setCursor(Qt::ArrowCursor);
        return;
    }
    const auto *note = notes.noteAt(viewportPosition);
    const auto hit = notes.noteInteractionAt(note, viewportPosition);
    const auto resizing = hit == Interaction::ResizeLeft || hit == Interaction::ResizeRight;
    // A joint resize requires the neighbor to share this boundary exactly.
    if (resizing && modifiers.testFlag(Qt::ShiftModifier)) {
        const auto neighbor =
            NoteAdjacencyUtils::neighborForEdge(scene.clip, note, notes.horizontalEdgeOf(hit));
        if (neighbor.neighbor && !neighbor.exactlyAdjacent) {
            scene.canvas->setCursor(Qt::ForbiddenCursor);
            return;
        }
    }
    scene.canvas->setCursor(resizing ? Qt::SizeHorCursor : Qt::ArrowCursor);
}

// Everything that must be undone when a pointer interaction is torn down
// without a release: window deactivation, or a second finger promoting the
// gesture to navigation.
void PianoRollController::abortPointerInteractions() {
    primaryPointerDown = false;
    text.hideHoverToolTips();
    disarmEdgeAutoScroll();
    notes.cancel();
    pitch.cancelPitchEdit();
    pitch.cancelPitchTransform();
    if (scene.editMode == EditPitchAnchor)
        pitch.anchorController.cancel();
    scene.scheduleSnapshot();
}

void PianoRollController::mousePress(QMouseEvent *event) {
    if (!scene.clip)
        return;
    text.hideHoverToolTips();
    wheel.stop();
    scene.viewport.stopAnimation();
    // On a precise-pointer press the touch affordance was just cleared
    // (EditorTouchController sees the event first)
    syncNoteHandleFrame();
    if (scene.editMode == DrawPitch || scene.editMode == ErasePitch ||
        scene.editMode == TracePitch) {
        pitch.beginPitchEdit(event->position(), event->button());
        return;
    }
    if (event->button() != Qt::LeftButton) {
        if (pitch.pitchTransformEnabled() && event->button() == Qt::RightButton)
            pitch.cancelPitchTransform();
        if (!EditorViewGlobal::isPitchEditMode(scene.editMode))
            notes.updateContextNoteSelection(notes.noteContextTargetAt(event->position()).note);
        return;
    }
    notes.cancel();
    // A pen erase stroke is routed by intent rather than by the toolbar:
    // the armed tool is not switched, so a plain left-button stroke that
    // carries the erase intent becomes the note erase path.
    if (scene.penEraseIntent() == EditorPenEraser::EraseNote) {
        notes.beginErase(event->position());
        return;
    }
    if (scene.editMode == EditPitchAnchor) {
        pitch.mousePressAnchor(event);
        return;
    }
    if (pitch.pitchTransformEnabled()) {
        pitch.mousePressPitchTransform(event->position());
        return;
    }
    if (notes.noteEditingEnabled()) {
        // A tap on the error badge asks for the reason instead of interacting
        if (const auto *badgeNote = text.errorBadgeAt(event->position())) {
            text.showErrorToolTip(badgeNote->id(),
                                  scene.clip->noteInferenceErrors().value(badgeNote->id()),
                                  scene.noteViewportRect(badgeNote));
            return;
        }
    }
    notes.press(event);
}

void PianoRollController::mouseMove(QMouseEvent *event) {
    const auto key = scene.keyAt(event->position());
    if (key != hoveredKey) {
        hoveredKey = key;
        emit scene.canvas->keyHovered(key);
    }
    // A precise pointer clears the touch handle even when no other redraw is pending.
    syncNoteHandleFrame();
    if (event->buttons() == Qt::NoButton) {
        updateNoteCursor(event->position(), event->modifiers());
        text.updateHoverToolTips(event->position());
    } else if (!primaryPointerDown || !text.overErrorBadge(event->globalPosition().toPoint())) {
        // Pointer motion within a pressed badge still belongs to the same tap.
        text.hideHoverToolTips();
    }
    // Suppress preview feedback when the current tool cannot accept the pen eraser.
    if (event->buttons() == Qt::NoButton &&
        EditorPenController::eraseHintRefused(scene.penEraserAction())) {
        notes.clearSplitPreview();
        pitch.anchorController.suspendHoverFeedback();
        return;
    }
    if (scene.editMode == EditPitchAnchor) {
        pitch.mouseMoveAnchor(event);
        return;
    }
    if (scene.editMode == SplitNote) {
        notes.updateSplitPreview(event->position());
        return;
    }
    if (pitch.pitchTransformEnabled()) {
        pitch.mouseMovePitchTransform(event->position());
        return;
    }
    if (pitch.pitchEditing() && event->buttons().testFlag(pitch.strokeButton())) {
        pitch.updatePitchEdit(event->position());
        return;
    }
    continueEdgeDragAt(event->position(), event->modifiers());
}

void PianoRollController::mouseRelease(QMouseEvent *event) {
    if (!scene.clip)
        return;
    if (pitch.pitchEditing()) {
        if (event->button() == pitch.strokeButton())
            pitch.commitPitchEdit(event->position());
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    if (scene.editMode == EditPitchAnchor) {
        pitch.mouseReleaseAnchor(event);
        return;
    }
    if (pitch.pitchTransformEnabled()) {
        pitch.mouseReleasePitchTransform(event->position());
        return;
    }
    if (notes.release())
        updateNoteCursor(event->position(), event->modifiers());
}
