#include "PianoRollPitchEditor.h"
#include <QCursor>
#include "PianoRollScene.h"
#include "PianoRollCanvasItem.h"
#include "PianoRollUtils.h"
#include "Model/AppStatus/AppStatus.h"
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>
#include <lite/Support/MathUtils.h>
#include <QKeyEvent>
#include <QMouseEvent>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace ClipEditorGlobal;

PianoRollPitchEditor::PianoRollPitchEditor(PianoRollScene &scene) : m_scene(scene) {
    anchorController.setCoordinateMapper({
        [this](const double x) { return qRound(m_scene.viewport.sceneXToTick(x)); },
        [this](const int tick) { return m_scene.viewport.tickToSceneX(tick); },
        [this](const double y) { return anchorValueAtSceneY(y); },
        [this](const int value) { return anchorSceneYForValue(value); },
    });
    anchorController.setHostCallbacks({
        [this] { return anchorSession.begin(m_scene.clip, ParamInfo::Pitch); },
        [this](const auto &curves) { anchorSession.publish(curves); },
        [this](auto reason) { anchorSession.finish(reason); },
        [this] { m_scene.scheduleSnapshot(); },
    });
    anchorController.setAlwaysVisible(true);
}

PianoRollPitchEditor::~PianoRollPitchEditor() {
    clearPitchPreview();
}

QPoint PianoRollPitchEditor::pitchPointAt(const QPointF &viewportPosition) const {
    const auto tick =
        std::max(0, MathUtils::round(static_cast<int>(m_scene.localTickAt(viewportPosition)),
                                     DrawCurve().step));
    const auto sceneY = m_scene.viewport.viewportToScene(viewportPosition).y();
    const auto value = qRound((127.5 - m_scene.viewport.sceneYToUnit(sceneY)) * 100.0);
    return {tick, std::clamp(value, 0, 12700)};
}

void PianoRollPitchEditor::clearPitchPreview() {
    qDeleteAll(pitchPreviewCurves);
    pitchPreviewCurves.clear();
    pitchDrawStroke = {};
    pitchTraceSource.clear();
    mergedPitchCurveCache.invalidate();
}

bool PianoRollPitchEditor::pitchTransformEnabled() const {
    return m_scene.editMode == ModulatePitch;
}

bool PianoRollPitchEditor::pitchTransformActive() const {
    return pitchTransform.phase() != CurveTransform::Phase::Idle;
}

CurveTransform::Overlay PianoRollPitchEditor::pitchTransformOverlay() const {
    return CurveTransform::overlay(
        pitchTransform.bounds(), 0., m_scene.canvas->height(), [this](int tick) {
            return m_scene.viewport.tickToSceneX(tick) - m_scene.horizontalOffset();
        });
}

void PianoRollPitchEditor::updatePitchTransformCursor(const QPointF &viewportPosition) {
    CurveTransform::Hit hit;
    if (pitchTransformEnabled() && pitchTransform.phase() == CurveTransform::Phase::Transforming)
        hit.cursor = Qt::SizeVerCursor;
    else if (pitchTransformEnabled() &&
             pitchTransform.phase() == CurveTransform::Phase::Adjusting &&
             pitchTransform.bounds().isValid())
        hit = pitchTransformOverlay().hitTest(viewportPosition, pitchBoundaryDrag.active());
    setPitchTransformHover(hit.boundary);
    m_scene.canvas->setCursor(hit.cursor);
}

void PianoRollPitchEditor::setPitchTransformHover(const int boundaryIndex) {
    if (pitchTransformHoveredBoundary == boundaryIndex)
        return;
    pitchTransformHoveredBoundary = boundaryIndex;
    m_scene.scheduleSnapshot();
}

void PianoRollPitchEditor::resetPitchTransformDrag() {
    pitchBoundaryDrag.end(pitchTransform);
    pitchTransformMouseDown = false;
    setPitchTransformHover(-1);
}

void PianoRollPitchEditor::resetForClip() {
    cancelPitchEdit();
    cancelPitchTransform();
    pitchTransform.clear();
    pitchTransformContext.clear();
    anchorController.cancel();
    mergedPitchCurveCache.invalidate();
}

void PianoRollPitchEditor::sourceChanged() {
    if (!pitchTransformEnabled() || pitchTransformCommitting)
        return;
    cancelPitchTransform();
    pitchTransformContext.invalidate();
    reloadPitchTransformSource();
}

void PianoRollPitchEditor::parameterChanged() {
    mergedPitchCurveCache.invalidate();
    loadAnchorCurvesFromModel();
    sourceChanged();
}

const QList<DrawCurve *> &
    PianoRollPitchEditor::mergedCurves(const QList<DrawCurve *> &original,
                                       const QList<DrawCurve *> &edited) const {
    return mergedPitchCurveCache.mergedCurves(original, edited);
}

void PianoRollPitchEditor::reloadPitchTransformSource() {
    if (!m_scene.clip || !pitchTransformEnabled()) {
        pitchTransform.clear();
        pitchTransformContext.clear();
        return;
    }
    const auto *pitch = m_scene.clip->params.getParamByName(ParamInfo::Pitch);
    if (!pitch) {
        pitchTransform.clear();
        pitchTransformContext.clear();
        return;
    }

    pitchTransformContext.rebuild(m_scene.clip);
    CurveTransform::Config config;
    config.kind = CurveTransform::Kind::ModulatePitch;
    config.partitions = pitchTransformContext.partitions();
    const auto clipStart = m_scene.clip->start();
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

void PianoRollPitchEditor::applyPitchTransformPreview() {
    auto preview = pitchTransform.buildEditedPreview();
    clearPitchPreview();
    pitchPreviewCurves = std::move(preview);
    m_scene.scheduleSnapshot();
}

void PianoRollPitchEditor::cancelPitchTransform(const bool update) {
    if (!pitchTransformActive())
        return;
    const auto wasTransforming = pitchTransform.phase() == CurveTransform::Phase::Transforming;
    pitchTransform.cancel();
    clearPitchPreview();
    resetPitchTransformDrag();
    if (wasTransforming)
        finishPitchEdit(EditSessionEndReason::Discard);
    m_scene.canvas->setCursor(Qt::ArrowCursor);
    if (update)
        m_scene.scheduleSnapshot();
}

bool PianoRollPitchEditor::beginPitchTransformEditSession() {
    pitchEditSessionId = editSessionManager->beginTransaction(
        AppStatus::EditObjectType::Param, m_scene.clip->id(), {}, {}, {}, {ParamInfo::Pitch});
    if (pitchEditSessionId == 0)
        return false;
    appStatus->currentEditObject = AppStatus::EditObjectType::Param;
    return true;
}

void PianoRollPitchEditor::finishPitchTransform() {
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
    m_scene.scheduleSnapshot();
}

void PianoRollPitchEditor::beginPitchTransformSelection(const QPointF &viewportPosition) {
    if (!pitchTransform.hasSource())
        reloadPitchTransformSource();
    if (!pitchTransform.hasSource())
        return;
    pitchTransformMouseDown = true;
    pitchTransformDragStartViewportPos = viewportPosition;
    pitchTransform.beginSelection(qRound(m_scene.localTickAt(viewportPosition)));
    applyPitchTransformPreview();
}

void PianoRollPitchEditor::mousePressPitchTransform(const QPointF &viewportPosition) {
    const auto phase = pitchTransform.phase();
    if (phase == CurveTransform::Phase::Idle) {
        beginPitchTransformSelection(viewportPosition);
        return;
    }
    if (phase != CurveTransform::Phase::Adjusting)
        return;

    const auto overlay = pitchTransformOverlay();
    const auto hit = overlay.hitTest(viewportPosition);
    if (hit.boundary >= 0) {
        pitchTransformMouseDown = true;
        pitchBoundaryDrag.begin(pitchTransform, overlay, hit.boundary, viewportPosition.x());
        m_scene.canvas->setCursor(Qt::SizeHorCursor);
        return;
    }
    if (hit.cursor == Qt::SizeVerCursor) {
        if (!pitchTransform.beginTransform())
            return;
        if (!beginPitchTransformEditSession()) {
            pitchTransform.cancel();
            clearPitchPreview();
            m_scene.scheduleSnapshot();
            return;
        }
        pitchTransformMouseDown = true;
        pitchTransformDragStartViewportPos = viewportPosition;
        m_scene.canvas->setCursor(Qt::SizeVerCursor);
        m_scene.scheduleSnapshot();
        return;
    }
    if (overlay.outside(viewportPosition.x()))
        cancelPitchTransform();
}

void PianoRollPitchEditor::mouseMovePitchTransform(const QPointF &viewportPosition) {
    if (!pitchTransformMouseDown)
        return;
    const auto phase = pitchTransform.phase();
    if (phase == CurveTransform::Phase::Selecting) {
        pitchTransform.updateSelection(qRound(m_scene.localTickAt(viewportPosition)));
        applyPitchTransformPreview();
        return;
    }
    if (phase == CurveTransform::Phase::Adjusting && pitchBoundaryDrag.active()) {
        if (!pitchBoundaryDrag.update(pitchTransform, viewportPosition.x(),
                                      qRound(m_scene.localTickAt(viewportPosition))))
            return;
        m_scene.canvas->setCursor(Qt::SizeHorCursor);
        applyPitchTransformPreview();
        return;
    }
    if (phase == CurveTransform::Phase::Transforming) {
        pitchTransform.updateTransform(viewportPosition.y() -
                                       pitchTransformDragStartViewportPos.y());
        m_scene.canvas->setCursor(Qt::SizeVerCursor);
        applyPitchTransformPreview();
    }
}

void PianoRollPitchEditor::mouseReleasePitchTransform(const QPointF &viewportPosition) {
    if (!pitchTransformMouseDown)
        return;
    const auto phase = pitchTransform.phase();
    if ((phase == CurveTransform::Phase::Adjusting && pitchBoundaryDrag.active()) ||
        phase == CurveTransform::Phase::Transforming) {
        mouseMovePitchTransform(viewportPosition);
    }
    pitchTransformMouseDown = false;
    if (phase == CurveTransform::Phase::Selecting) {
        pitchTransform.finishSelection(qRound(m_scene.localTickAt(viewportPosition)));
        applyPitchTransformPreview();
    } else if (phase == CurveTransform::Phase::Adjusting && pitchBoundaryDrag.active()) {
        resetPitchTransformDrag();
        m_scene.scheduleSnapshot();
    } else if (phase == CurveTransform::Phase::Transforming) {
        finishPitchTransform();
    }
    updatePitchTransformCursor(viewportPosition);
}

void PianoRollPitchEditor::finishPitchEdit(const EditSessionEndReason reason) {
    if (pitchEditSessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == pitchEditSessionId) {
        editSessionManager->endTransaction(pitchEditSessionId, reason);
    }
    pitchEditSessionId = 0;
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

bool PianoRollPitchEditor::pitchEditing() const {
    return pitchStrokeButton != Qt::NoButton;
}

void PianoRollPitchEditor::cancelPitchEdit(const bool update) {
    if (!pitchEditing())
        return;
    clearPitchPreview();
    pitchStrokeButton = Qt::NoButton;
    pitchMouseMoved = false;
    finishPitchEdit(EditSessionEndReason::Discard);
    if (update)
        m_scene.scheduleSnapshot();
}

void PianoRollPitchEditor::beginPitchEdit(const QPointF &viewportPosition, Qt::MouseButton button) {
    if (pitchEditing() || editSessionManager->hasActiveTransaction())
        return;
    const auto *pitch = m_scene.clip->params.getParamByName(ParamInfo::Pitch);
    if (!pitch)
        return;

    pitchEditType = DrawCurveEditUtils::strokeMode(
        button,
        m_scene.editMode == ErasePitch || m_scene.penEraseIntent() == EditorPenEraser::EraseParam,
        m_scene.editMode == TracePitch);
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
        pitchDrawStroke = DrawCurveEditUtils::beginStroke(pitchPreviewCurves, pitchMouseDownPos);
        if (pitchEditType == DrawCurveEditUtils::StrokeMode::Trace) {
            const auto original = AppModelUtils::getDrawCurves(pitch->curves(Param::Original));
            pitchTraceSource.capture(original);
        }
    }

    pitchEditSessionId = editSessionManager->beginTransaction(
        AppStatus::EditObjectType::Param, m_scene.clip->id(), {}, {}, {}, {ParamInfo::Pitch});
    appStatus->currentEditObject = AppStatus::EditObjectType::Param;
    pitchStrokeButton = button;
    m_scene.scheduleSnapshot();
}

void PianoRollPitchEditor::updatePitchEdit(const QPointF &viewportPosition) {
    if (!pitchEditing())
        return;

    const auto current = pitchPointAt(viewportPosition);
    if (current == pitchPreviousPos)
        return;
    if (current.x() == pitchPreviousPos.x())
        return;
    const auto [startTick, endTick] =
        DrawCurveEditUtils::strokeTickRange(pitchPreviousPos.x(), current.x());

    std::optional<bool> changed;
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

    if (!changed) {
        cancelPitchEdit(true);
        return;
    }
    pitchMouseMoved = pitchMouseMoved || *changed;
    mergedPitchCurveCache.invalidate();
    pitchPreviousPos = current;
    m_scene.scheduleSnapshot();
}

void PianoRollPitchEditor::commitPitchEdit(const QPointF &viewportPosition) {
    if (!pitchEditing())
        return;
    updatePitchEdit(viewportPosition);
    if (!pitchEditing())
        return;
    if (pitchMouseMoved)
        PianoRollUtils::editPitch(pitchPreviewCurves);
    clearPitchPreview();
    pitchStrokeButton = Qt::NoButton;
    pitchMouseMoved = false;
    finishPitchEdit(EditSessionEndReason::Commit);
    m_scene.scheduleSnapshot();
}

int PianoRollPitchEditor::anchorValueAtSceneY(const double sceneY) const {
    return std::clamp(qRound((127.5 - m_scene.viewport.sceneYToUnit(sceneY)) * 100.0), 0, 12700);
}

double PianoRollPitchEditor::anchorSceneYForValue(const int value) const {
    return m_scene.viewport.unitToSceneY((12700 - std::clamp(value, 0, 12700) + 50) / 100.0);
}

void PianoRollPitchEditor::loadAnchorCurvesFromModel() {
    QList<AnchorCurve *> curves;
    if (m_scene.clip) {
        if (const auto *pitch = m_scene.clip->params.getParamByName(ParamInfo::Pitch)) {
            for (auto *curve : pitch->curves(Param::Edited)) {
                if (curve->type() == Curve::Anchor)
                    curves.append(static_cast<AnchorCurve *>(curve));
            }
        }
    }
    anchorController.loadFromModel(curves);
}

void PianoRollPitchEditor::mousePressAnchor(QMouseEvent *event) {
    anchorController.pressAt(m_scene.scenePositionAt(event->position()), event->button());
}

void PianoRollPitchEditor::mouseMoveAnchor(QMouseEvent *event) {
    if (!anchorController.state().cursorInView)
        anchorController.hoverEnter();
    anchorController.moveAt(m_scene.scenePositionAt(event->position()), event->buttons());
}

void PianoRollPitchEditor::mouseReleaseAnchor(QMouseEvent *event) {
    anchorController.releaseAt(m_scene.scenePositionAt(event->position()), event->button());
}

bool PianoRollPitchEditor::keyPressAnchor(QKeyEvent *event) {
    return anchorController.handleKeyPress(event->key());
}
