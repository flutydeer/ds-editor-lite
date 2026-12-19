#ifndef ANCHOROVERLAYPAINTER_H
#define ANCHOROVERLAYPAINTER_H

#include "AnchorEditController.h"
#include "AnchorStyle.h"
#include "UI/Views/ClipEditor/PianoRoll/PitchDisplayStrategy.h"
#include <QRectF>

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

protected:
    void applyAnchorTheme(const ThemeManager &theme);
    virtual void invalidateAnchors() = 0;

private:
    [[nodiscard]] double valueToSceneY(double value) const;
    [[nodiscard]] double sceneYToValue(double y) const;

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

    AnchorStyle m_style;
};

#endif // ANCHOROVERLAYPAINTER_H
