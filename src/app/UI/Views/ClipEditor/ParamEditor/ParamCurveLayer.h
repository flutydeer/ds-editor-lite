#ifndef PARAMCURVELAYER_H
#define PARAMCURVELAYER_H

#include "Interface/IAtomicAction.h"
#include "UI/Views/ClipEditor/CurveTransform/CurveTransformSession.h"
#include "UI/Views/ClipEditor/DrawCurveEditUtils.h"
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <QRectF>

#include <QColor>

#include <optional>
#include <utility>

class ParamProperties;
class AnchorCurve;
class QPainterPath;
class QPen;
class QPainter;

// Curve editing, hit coordinates and vector drawing shared by the parameter and pitch editors.
// All coordinates supplied by the pointer handlers are local to the visible canvas.

class ParamCurveLayer : public IAtomicAction {

public:
    struct TransformLabel {
        QRectF bounds;
        QColor color;
        QString text;
    };

    explicit ParamCurveLayer(const ParamProperties &properties);
    ~ParamCurveLayer() override;

    void setGeometry(const QRectF &viewport, double pixelsPerTick, double sceneHeight);
    void pressAt(const QPointF &position, Qt::MouseButton button);
    void moveAt(const QPointF &position);
    void releaseAt(const QPointF &position, Qt::MouseButton button);
    void hoverAt(const QPointF &position);
    void leave();
    void ungrab();
    void draw(QPainter *painter, double dpr, TransformLabel *label = nullptr) const;
    void setParamProperties(const ParamProperties &properties);
    void loadOriginal(const QList<DrawCurve *> &curves);
    void loadEdited(const QList<DrawCurve *> &curves);
    void loadAnchorEdited(const QList<AnchorCurve *> &curves);
    void clearParams();
    void cancelEdit();
    void setEraseMode(bool on);
    void setTraceMode(bool on);
    void setCurveTransformMode(std::optional<CurveTransform::Kind> kind,
                               std::function<double(int)> tickToMilliseconds = {},
                               QList<CurveTransform::Interval> partitions = {},
                               std::function<std::optional<double>(int)> pitchBaselineAtTick = {});
    void setBaseCurveVisible(bool visible);
    [[nodiscard]] const QList<DrawCurve *> &editedCurves() const;
    [[nodiscard]] double sceneYForValue(double value) const;
    [[nodiscard]] double valueAtSceneY(double y) const;
    [[nodiscard]] std::pair<double, double> valueViewport() const;
    [[nodiscard]] std::pair<double, double> normalizedValueViewport() const;
    bool setValueViewport(double minimum, double maximum);
    bool setNormalizedValueViewport(double minimum, double maximum);
    void discardAction() override;
    void commitAction() override;

    [[nodiscard]] QColor graduateColor() const;
    void setGraduateColor(const QColor &color);
    [[nodiscard]] QColor originalCurveColor() const;
    void setOriginalCurveColor(const QColor &color);
    [[nodiscard]] QColor editedCurveColor() const;
    void setEditedCurveColor(const QColor &color);
    [[nodiscard]] QColor backgroundLayerColor() const;
    void setBackgroundLayerColor(const QColor &color);

    [[nodiscard]] bool useTrackColorForEditedCurve() const;
    void setUseTrackColorForEditedCurve(bool on);

protected:
    enum class EditNotification { Started, Committed, Discarded };
    virtual void notifyEdit(EditNotification stage) = 0;
    virtual void publishEdit(const QList<DrawCurve *> &curves) = 0;
    virtual void invalidateCurves() = 0;
    virtual void applyCurveCursor(std::optional<Qt::CursorShape> shape) = 0;
    [[nodiscard]] virtual bool backgroundLayer() const = 0;
    [[nodiscard]] virtual int curveTrackColorIndex() const = 0;
    [[nodiscard]] virtual double valueToSceneY(double value) const;
    [[nodiscard]] virtual double sceneYToValue(double y) const;
    [[nodiscard]] const QList<DrawCurve *> &originalCurves() const;
    void drawCurveBorder(QPainter *painter, const QList<DrawCurve *> &curves, double dpr = 0) const;
    void drawCurveTransformOverlay(QPainter *painter, TransformLabel *label = nullptr) const;
    [[nodiscard]] QColor resolvedEditedCurveColor() const;

private:
    void drawGraduates(QPainter *painter) const;

    [[nodiscard]] QRectF curveRect() const {
        return {QPointF(), m_viewport.size()};
    }

    [[nodiscard]] double localX(double tick) const {
        return tick * m_pixelsPerTick - m_viewport.left();
    }

    [[nodiscard]] double tickAtSceneX(double x) const {
        return x / m_pixelsPerTick;
    }

    [[nodiscard]] double firstVisibleTick() const {
        return tickAtSceneX(m_viewport.left());
    }

    [[nodiscard]] double lastVisibleTick() const {
        return tickAtSceneX(m_viewport.right());
    }

    QRectF m_viewport;
    double m_pixelsPerTick = 1.0;
    double m_sceneHeight = 0.0;
    bool cancelEditState();
    void drawCurvePolygon(QPainter *painter, const QList<DrawCurve *> &curves, double dpr) const;
    void drawEditedCurveBorders(QPainter *painter, const QPen &pen, double dpr) const;
    [[nodiscard]] QPainterPath anchorCoveragePath() const;
    void reloadCurveTransformSource();
    void applyCurveTransformPreview();
    bool cancelCurveTransform(bool notifyDiscard);
    void finishCurveTransform();
    void transformPress(const QPointF &position, Qt::MouseButton button);
    void transformMove(const QPointF &position);
    void transformRelease(const QPointF &position, Qt::MouseButton button);
    void resetCurveTransformBoundaryDrag();
    void updateCurveTransformCursor(const QPointF &itemPos);
    void setCurveTransformHover(int boundaryIndex);
    [[nodiscard]] QRectF curveTransformFactorHandleRect() const;
    [[nodiscard]] QVector<double> curveTransformBoundaryPositions() const;
    [[nodiscard]] CurveTransform::Boundary curveTransformBoundaryAt(int index) const;
    [[nodiscard]] int curveTransformBoundaryIndexAt(double itemX) const;
    [[nodiscard]] bool curveTransformVerticalDragAreaContains(const QPointF &itemPos) const;
    bool m_showDebugInfo = false;

    using StrokeMode = DrawCurveEditUtils::StrokeMode;

    bool m_mouseDown = false;
    Qt::MouseButton m_mouseDownButton = Qt::NoButton;
    QPoint m_mouseDownPos; // x: tick, y: value
    QPoint m_prevPos;
    DrawCurveEditUtils::StrokeState m_drawStroke;
    DrawCurveEditUtils::GeneratedCurveSnapshot m_traceSource;
    StrokeMode m_editType = StrokeMode::None;
    bool m_eraseMode = false;
    bool m_traceMode = false;
    bool m_baseCurveVisible = true;
    bool m_mouseMoved = false;
    QList<DrawCurve *> m_drawCurvesEdited;
    QList<DrawCurve *> m_anchorCurvesEdited;
    QList<DrawCurve *> m_drawCurvesOriginal;
    QList<DrawCurve *> m_drawCurvesEditedBak;

    std::optional<CurveTransform::Kind> m_curveTransformKind;
    CurveTransform::Config m_curveTransformConfig;
    CurveTransform::Session m_curveTransform;
    bool m_transformBoundaryDragging = false;
    bool m_transformBoundaryResolved = false;
    int m_transformBoundaryInitialIndex = -1;
    CurveTransform::Boundary m_transformBoundary = CurveTransform::Boundary::None;
    QPointF m_transformDragStartItemPos;
    QPointF m_transformDragStartScenePos;
    QVector<double> m_transformBoundaryStartPositions;
    int m_curveTransformHoveredBoundary = -1;

    [[nodiscard]] double valueToItemY(double value) const;
    const int paddingTopBottom = 2;
    const ParamProperties *m_properties;
    double m_valueViewportMinimum = 0.0;
    double m_valueViewportMaximum = 1.0;

    // Base colors; per-layer alpha (foreground/background) is applied in paint()
    QColor m_graduateColor = {72, 75, 78};
    QColor m_originalCurveColor = {255, 255, 255, 96};
    QColor m_editedCurveColor = {255, 255, 255};
    QColor m_backgroundLayerColor = {41, 44, 54};
    bool m_useTrackColorForEditedCurve = false;
};

#endif // PARAMCURVELAYER_H
