#include "ParamEditorRaster.h"
#include "ParamCurveLayer.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorOverlayPainter.h"
#include "UI/Utils/ScreenTextImage.h"
#include <QPainter>
#include <QQuickWindow>
#include <cmath>

qreal ParamEditorRaster::scale(const QQuickWindow *window) {
    // The scene graph uses float coordinates. Keep an effectively integral DPR
    // on the same raster path as the native cosmetic and dashed pens.
    return window ? qreal(float(window->effectiveDevicePixelRatio())) : 1.0;
}

PreviousPlaybackLine::PreviousPlaybackLine(QQuickItem *parent) : PixelAlignedPaintedItem(parent) {
    setAntialiasing(true);
    setWidth(4);
    setAcceptedMouseButtons(Qt::NoButton);
}

void PreviousPlaybackLine::setLine(double position, double extent, const QColor &color,
                                   const QPointF &phase) {
    setHeight(extent);
    const auto dpr = ParamEditorRaster::scale(window());
    const auto origin = (std::floor(position * dpr) - 2) / dpr;
    setX(origin);
    const QPointF start(position - origin + phase.x() / dpr, phase.y() / dpr);
    if (m_start != start || m_color != color) {
        m_start = start;
        m_color = color;
        update();
    }
}

void PreviousPlaybackLine::paint(QPainter *painter) {
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(m_color, 1.0, Qt::DashLine));
    const auto dpr = ParamEditorRaster::scale(window());
    const auto matrix = painter->deviceTransform();
    if (matrix.m11() > 0 && matrix.m22() > 0 &&
        (!qFuzzyCompare(float(matrix.m11()), float(dpr)) ||
         !qFuzzyCompare(float(matrix.m22()), float(dpr))))
        painter->scale(dpr / matrix.m11(), dpr / matrix.m22());
    painter->drawLine(QLineF(m_start, m_start + QPointF(0, height())));
}

void ParamEditorRaster::render(const QSize &pixels, qreal dpr, const QPointF &pixelPhase,
                               const QColor &canvasColor, const QFont &font,
                               const ParamCurveLayer *background, const ParamCurveLayer *foreground,
                               const AnchorOverlayPainter &anchors) {
    if (m_image.size() != pixels)
        m_image = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
    if (m_image.isNull())
        return;
    m_image.setDevicePixelRatio(dpr);
    m_image.fill(canvasColor);
    QPainter painter(&m_image);
    painter.setFont(font);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(pixelPhase / dpr);
    if (background) {
        painter.save();
        background->draw(&painter, dpr);
        painter.restore();
    }
    if (foreground) {
        ParamCurveLayer::TransformLabel label;
        painter.save();
        foreground->draw(&painter, dpr, &label);
        painter.restore();
        if (!label.text.isEmpty()) {
            painter.setPen(label.color);
            ScreenTextImage::drawText(painter, label.bounds, Qt::AlignCenter, label.text);
        }
        anchors.drawAnchors(&painter, dpr);
    }
}
