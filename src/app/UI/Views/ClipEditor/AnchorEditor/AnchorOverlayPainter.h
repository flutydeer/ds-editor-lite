#ifndef ANCHOROVERLAYPAINTER_H
#define ANCHOROVERLAYPAINTER_H

#include "AnchorEditController.h"
#include "UI/Views/ClipEditor/PianoRoll/PitchDisplayStrategy.h"
#include <QRectF>

#include <QColor>

#include <functional>

class AnchorNode;
class QPainterPath;
class QPainter;

class AnchorOverlayPainter {

public:
    using ValueMapper = std::function<double(double)>;

    AnchorOverlayPainter(ValueMapper valueToSceneY, ValueMapper sceneYToValue);

    virtual ~AnchorOverlayPainter() = default;
    void setAnchorViewport(const QRectF &viewport, double pixelsPerTick);
    void drawAnchors(QPainter *painter, double dpr) const;
    void setOverlayState(const AnchorEditor::AnchorOverlayState *state);
    void setDisplayMode(PitchDisplayMode mode);
    void setValueMappers(ValueMapper valueToSceneY, ValueMapper sceneYToValue);
    [[nodiscard]] double valueToSceneY(double value) const;
    [[nodiscard]] double sceneYToValue(double y) const;

    [[nodiscard]] QColor anchorColor() const;
    void setAnchorColor(const QColor &color);
    [[nodiscard]] QColor anchorSelectedColor() const;
    void setAnchorSelectedColor(const QColor &color);
    [[nodiscard]] QColor anchorCurveColor() const;
    void setAnchorCurveColor(const QColor &color);
    [[nodiscard]] QColor anchorPreviewColor() const;
    void setAnchorPreviewColor(const QColor &color);

protected:
    virtual void invalidateAnchors() = 0;

private:
    double localX(double tick) const {
        return tick * m_pixelsPerTick - m_viewport.left();
    }

    double localY(double y) const {
        return y - m_viewport.top();
    }

    double tickAtSceneX(double x) const {
        return x / m_pixelsPerTick;
    }

    QRectF m_viewport;
    double m_pixelsPerTick = 1.0;

    void drawAnchorCurves(QPainter *painter, double dpr) const;
    void drawPreviewCurve(QPainter *painter, double dpr) const;
    void drawMergePreviewCurve(QPainter *painter, double dpr) const;
    void drawDragPreviewCurve(QPainter *painter, double dpr) const;
    void drawSelectionRect(QPainter *painter) const;

    [[nodiscard]] QPainterPath interpolatedPath(const QList<AnchorNode *> &nodes,
                                                double devicePixelRatio) const;

    const AnchorEditor::AnchorOverlayState *m_state = nullptr;
    PitchDisplayMode m_displayMode = PitchDisplayMode::Final;
    ValueMapper m_valueToSceneY;
    ValueMapper m_sceneYToValue;

    // Base colors; state-dependent alphas (active/preview tiers) are applied in draw methods
    QColor m_anchorColor = {220, 220, 220};
    QColor m_anchorSelectedColor = {155, 186, 255};
    QColor m_anchorCurveColor = {220, 220, 220};
    QColor m_anchorPreviewColor = {155, 186, 255};
};

#endif // ANCHOROVERLAYPAINTER_H
