#pragma once

#include <QImage>
#include "UI/Quick/PixelAlignment.h"

class AnchorOverlayPainter;
class ParamCurveLayer;

// Finish the plot during polish so scene graph synchronization only copies pixels.
class ParamEditorRaster {
public:
    static qreal scale(const QQuickWindow *window);
    void render(const QRectF &bounds, qreal dpr, const QPointF &pixelPhase,
                const QColor &canvasColor, const QFont &font, const ParamCurveLayer *background,
                const ParamCurveLayer *foreground, const AnchorOverlayPainter &anchors);
    void paint(QPainter *painter) const;

private:
    QImage m_image;
};

class ParamPlaybackLine final : public PixelAlignedPaintedItem {
public:
    ParamPlaybackLine(Qt::PenStyle style, QQuickItem *parent);
    void setLine(double position, double extent, const QColor &color, const QPointF &phase);

private:
    void paint(QPainter *painter) override;

    const Qt::PenStyle m_style;
    QColor m_color;
    QPointF m_start;
};
