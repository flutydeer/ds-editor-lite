#include "ParamValueAxis.h"

#include "UI/Utils/ScreenTextImage.h"
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <algorithm>

ParamValueAxis::ParamValueAxis(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    setAcceptedMouseButtons(Qt::NoButton);
    connect(this, &ParamValueAxis::appearanceChanged, this, [this] { update(); });
}

void ParamValueAxis::setValues(const QString &upper, const QString &lower) {
    if (upper == m_upperValue && lower == m_lowerValue)
        return;
    m_upperValue = upper;
    m_lowerValue = lower;
    emit appearanceChanged();
}

void ParamValueAxis::setPixelOffset(QPointF offset) {
    if (m_pixelOffset == offset)
        return;
    m_pixelOffset = offset;
    update();
}

int ParamValueAxis::labelHeight() const {
    const QFontMetrics metrics(m_labelFont);
    return metrics
        .boundingRect(QRect(0, 0, qMax(1, qRound(width()) - 8), 2000), Qt::AlignRight, m_lowerValue)
        .height();
}

void ParamValueAxis::paint(QPainter *painter) {
    const auto dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const auto transform = painter->deviceTransform();
    if (transform.m11() > 0 && transform.m22() > 0)
        painter->scale(dpr / transform.m11(), dpr / transform.m22());
    const auto radius = std::min({6.0, width(), height()});
    QPainterPath background;
    background.moveTo(0, 0);
    background.lineTo(width(), 0);
    background.lineTo(width(), height());
    background.lineTo(radius, height());
    background.arcTo(0, height() - 2 * radius, 2 * radius, 2 * radius, -90, -90);
    background.closeSubpath();
    painter->fillPath(background, m_panelColor);
    painter->translate(m_pixelOffset);
    painter->setFont(m_labelFont);
    painter->setPen(m_textColor);
    const qreal row = labelHeight();
    ScreenTextImage::drawText(*painter, QRectF(4, 0, width() - 8, row), Qt::AlignRight,
                              m_upperValue);
    ScreenTextImage::drawText(*painter, QRectF(4, height() - row, width() - 8, row), Qt::AlignRight,
                              m_lowerValue);
}
