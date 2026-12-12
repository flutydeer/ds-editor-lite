#pragma once

#include "ParamCurveLayer.h"
#include <QPicture>
#include <QQuickPaintedItem>

// The GUI thread records the layers during polish. Painting only reads the recorded frame.
struct ParamEditorRaster {
    QPicture curves;
    QPicture anchors;
    ParamCurveLayer::TransformLabel label;

    static qreal scale(const QQuickWindow *window);
    void paint(QPainter *painter, const QRectF &bounds, qreal dpr, const QPointF &pixelPhase,
               const QColor &canvasColor, const QFont &font) const;
};

class ParamPlaybackLine final : public QQuickPaintedItem {
public:
    ParamPlaybackLine(Qt::PenStyle style, QQuickItem *parent);
    void setLine(double position, double extent, const QColor &color, const QPointF &phase);

private:
    void paint(QPainter *painter) override;

    const Qt::PenStyle m_style;
    QColor m_color;
    QPointF m_start;
};
