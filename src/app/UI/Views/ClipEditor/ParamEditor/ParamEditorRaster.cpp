#include "ParamEditorRaster.h"
#include "UI/Utils/ScreenTextImage.h"
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <algorithm>
#include <cmath>

qreal ParamEditorRaster::scale(const QQuickWindow *window) {
    // The scene graph uses float coordinates. Keep an effectively integral DPR
    // on the same raster path as the native cosmetic and dashed pens.
    return window ? qreal(float(window->effectiveDevicePixelRatio())) : 1.0;
}

ParamPlaybackLine::ParamPlaybackLine(Qt::PenStyle style, QQuickItem *parent)
    : QQuickPaintedItem(parent), m_style(style) {
    setAntialiasing(true);
    setWidth(4);
    setAcceptedMouseButtons(Qt::NoButton);
}

void ParamPlaybackLine::setLine(double position, double extent, const QColor &color, const QPointF &phase) {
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

void ParamPlaybackLine::paint(QPainter *painter) {
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(m_color, 1.0, m_style));
    const auto dpr = ParamEditorRaster::scale(window());
    const auto matrix = painter->deviceTransform();
    if (matrix.m11() > 0 && matrix.m22() > 0 &&
        (!qFuzzyCompare(float(matrix.m11()), float(dpr)) ||
         !qFuzzyCompare(float(matrix.m22()), float(dpr))))
        painter->scale(dpr / matrix.m11(), dpr / matrix.m22());
    painter->drawLine(QLineF(m_start, m_start + QPointF(0, height())));
}


void ParamEditorRaster::paint(QPainter *painter, const QRectF &bounds, qreal dpr,
                              const QPointF &pixelPhase, const QColor &canvasColor,
                              const QFont &font) const {
    // A Quick texture rounds each dimension independently at fractional scale.
    const auto matrix = painter->deviceTransform();
    if (matrix.m11() > 0 && matrix.m22() > 0)
        painter->scale(dpr / matrix.m11(), dpr / matrix.m22());
    const auto physicalPaintTransform = painter->worldTransform();
    const auto radius = std::min({6.0, bounds.width(), bounds.height()});
    const auto right = bounds.right() + pixelPhase.x() / dpr;
    const auto bottom = bounds.bottom() + pixelPhase.y() / dpr;
    QPainterPath backdrop;
    backdrop.moveTo(0, 0);
    backdrop.lineTo(bounds.width(), 0);
    backdrop.lineTo(bounds.width(), bottom - radius);
    backdrop.lineTo(right, bottom - radius);
    backdrop.arcTo(right - 2 * radius, bottom - 2 * radius, 2 * radius, 2 * radius, 0, -90);
    backdrop.lineTo(right - radius, bounds.height());
    backdrop.lineTo(0, bounds.height());
    backdrop.closeSubpath();
    painter->fillPath(backdrop, canvasColor);
    painter->translate(pixelPhase / dpr);
    painter->drawPicture(QPointF(), curves);
    if (!label.text.isEmpty()) {
        painter->setFont(font);
        painter->setPen(label.color);
        ScreenTextImage::drawText(*painter, label.bounds, Qt::AlignCenter,
                                  label.text);
    }
    if (!anchors.isNull())
        painter->drawPicture(QPointF(), anchors);
    if (!pixelPhase.isNull()) {
        // A rounded offscreen texture can contain part of the adjacent panel border.
        // Keep that coverage transparent when the two surfaces are composed.
        const QRectF pixels(QPointF(), QSizeF(qRound(bounds.width() * dpr), qRound(bounds.height() * dpr)) / dpr);
        const auto aligned = bounds.translated(pixelPhase / dpr);
        painter->save();
        painter->setWorldTransform(physicalPaintTransform);
        painter->setCompositionMode(QPainter::CompositionMode_DestinationOut);
        if (aligned.right() < pixels.right())
            painter->fillRect(
                QRectF(aligned.right(), 0, pixels.right() - aligned.right(), pixels.height()),
                Qt::black);
        if (aligned.bottom() < pixels.bottom())
            painter->fillRect(
                QRectF(0, aligned.bottom(), pixels.width(), pixels.bottom() - aligned.bottom()),
                Qt::black);
        if (aligned.left() > 0)
            painter->fillRect(QRectF(0, 0, aligned.left(), pixels.height()), Qt::black);
        if (aligned.top() > 0)
            painter->fillRect(QRectF(0, 0, pixels.width(), aligned.top()), Qt::black);
        painter->restore();
    }
}
