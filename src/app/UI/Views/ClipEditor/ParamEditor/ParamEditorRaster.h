#pragma once

#include <QImage>
#include "UI/Quick/PixelAlignment.h"

class AnchorOverlayPainter;
class ParamCurveLayer;

// Prepare the plot during polish, before scene graph synchronization.
class ParamEditorRaster {
public:
    static qreal scale(const QQuickWindow *window);
    void render(const QSize &pixels, qreal dpr, const QPointF &pixelPhase,
                const QColor &canvasColor, const QFont &font, const ParamCurveLayer *background,
                const ParamCurveLayer *foreground, const AnchorOverlayPainter &anchors);
    const QImage &image() const { return m_image; }

private:
    QImage m_image;
};

class PreviousPlaybackLine final : public PixelAlignedPaintedItem {
public:
    explicit PreviousPlaybackLine(QQuickItem *parent);
    void setLine(double position, double extent, const QColor &color, const QPointF &phase);

private:
    void paint(QPainter *painter) override;

    QColor m_color;
    QPointF m_start;
};
