#pragma once

#include "PitchDisplayStrategy.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorEditSession.h"
#include "UI/Views/ClipEditor/CurveTransform/CurveTransformSession.h"
#include "UI/Views/ClipEditor/CurveTransform/PitchCurveTransformContext.h"
#include "UI/Views/ClipEditor/DrawCurveEditUtils.h"
#include "UI/Views/ClipEditor/CurveTransform/CurveTransformOverlay.h"
#include "Modules/Inference/EditSessionManager.h"
#include <QPointF>

class QMouseEvent;
class QKeyEvent;
struct PianoRollScene;

class PianoRollPitchEditor {
public:
    explicit PianoRollPitchEditor(PianoRollScene &scene);
    ~PianoRollPitchEditor();

    [[nodiscard]] bool pitchTransformEnabled() const;
    [[nodiscard]] bool pitchTransformActive() const;
    void updatePitchTransformCursor(const QPointF &viewportPosition);
    void setPitchTransformHover(const int boundaryIndex);
    void reloadPitchTransformSource();
    void cancelPitchTransform(const bool update = true);
    void mousePressPitchTransform(const QPointF &viewportPosition);
    void mouseMovePitchTransform(const QPointF &viewportPosition);
    void mouseReleasePitchTransform(const QPointF &viewportPosition);
    bool pitchEditing() const;
    void cancelPitchEdit(const bool update = true);
    void beginPitchEdit(const QPointF &viewportPosition, Qt::MouseButton button);
    void updatePitchEdit(const QPointF &viewportPosition);
    void commitPitchEdit(const QPointF &viewportPosition);
    int anchorValueAtSceneY(const double sceneY) const;
    void loadAnchorCurvesFromModel();
    void mousePressAnchor(QMouseEvent *event);
    void mouseMoveAnchor(QMouseEvent *event);
    void mouseReleaseAnchor(QMouseEvent *event);
    bool keyPressAnchor(QKeyEvent *event);

    void resetForClip();
    void sourceChanged();
    void parameterChanged();

    [[nodiscard]] bool pointerDown() const {
        return pitchEditing() || pitchTransformMouseDown;
    }

    [[nodiscard]] Qt::MouseButton strokeButton() const {
        return pitchStrokeButton;
    }

    [[nodiscard]] const QList<DrawCurve *> &preview() const {
        return pitchPreviewCurves;
    }

    [[nodiscard]] const QList<DrawCurve *> &mergedCurves(const QList<DrawCurve *> &original,
                                                         const QList<DrawCurve *> &edited) const;

    [[nodiscard]] const CurveTransform::Session &transform() const {
        return pitchTransform;
    }

    [[nodiscard]] int hoveredBoundary() const {
        return pitchTransformHoveredBoundary;
    }

    AnchorEditor::AnchorEditController anchorController;

private:
    void clearPitchPreview();
    QPoint pitchPointAt(const QPointF &viewportPosition) const;
    [[nodiscard]] CurveTransform::Overlay pitchTransformOverlay() const;
    void resetPitchTransformDrag();
    void applyPitchTransformPreview();
    bool beginPitchTransformEditSession();
    void finishPitchTransform();
    void beginPitchTransformSelection(const QPointF &viewportPosition);
    void finishPitchEdit(const EditSessionEndReason reason);
    double anchorSceneYForValue(const int value) const;

    PianoRollScene &m_scene;
    QList<DrawCurve *> pitchPreviewCurves;
    mutable PitchDisplayStrategy::MergedCurveCache mergedPitchCurveCache;
    CurveTransform::Session pitchTransform;
    CurveTransform::PitchContext pitchTransformContext;
    bool pitchTransformMouseDown = false;
    bool pitchTransformCommitting = false;
    int pitchTransformHoveredBoundary = -1;
    Qt::MouseButton pitchStrokeButton = Qt::NoButton;
    DrawCurveEditUtils::StrokeMode pitchEditType = DrawCurveEditUtils::StrokeMode::None;
    bool pitchMouseMoved = false;
    quint64 pitchEditSessionId = 0;
    QPoint pitchMouseDownPos;
    QPoint pitchPreviousPos;
    DrawCurveEditUtils::StrokeState pitchDrawStroke;
    DrawCurveEditUtils::GeneratedCurveSnapshot pitchTraceSource;
    CurveTransform::BoundaryDrag pitchBoundaryDrag;
    QPointF pitchTransformDragStartViewportPos;
    AnchorEditor::EditSession anchorSession;
};
