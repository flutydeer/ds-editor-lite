#include "EditorRoundedRect.h"

#include <QPainter>

void EditorRoundedRect::paintFill(QPainter &painter, const QColor &fill) const {
    if (bounds.isEmpty() || !fill.alpha())
        return;
    painter.setPen(Qt::NoPen);
    painter.setBrush(fill);
    painter.drawRoundedRect(bounds, radius, radius);
}

void EditorRoundedRect::paintBorder(QPainter &painter, const QColor &border) const {
    if (bounds.isEmpty() || halfPen <= 0 || !border.alpha())
        return;
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(border, 2 * halfPen));
    painter.drawRoundedRect(bounds, radius, radius);
}

void EditorRoundedRect::paint(QPainter &painter, const QColor &fill, const QColor &border) const {
    paintFill(painter, fill);
    paintBorder(painter, border);
}

bool EditorRoundedRect::canSampleCorner(float halfWidth, float halfHeight, float radius,
                                        float halfPen) {
    // An isolated corner is reusable only if the opposite arc cannot touch the same pixel.
    constexpr float maxSampledRadius = 16;
    return radius > 0 && radius <= maxSampledRadius && halfPen <= maxSampledRadius &&
           std::min(halfWidth, halfHeight) - radius > 0.5f;
}

QImage EditorRoundedRect::cornerCoverage(qreal radius, qreal halfPen, qreal scale) {
    const int inset = qCeil(radius + halfPen + 2);
    const int cell = inset * 3 + 4;
    QImage samples(cell * cornerSamples, cell * cornerSamples, QImage::Format_RGB32);
    samples.fill(Qt::black);
    samples.setDevicePixelRatio(scale);
    QPainter painter(&samples);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setCompositionMode(QPainter::CompositionMode_Plus);
    for (int y = 0; y < cornerSamples; ++y) {
        for (int x = 0; x < cornerSamples; ++x) {
            const QPointF center(x * cell + inset + qreal(x) / cornerSamples,
                                 y * cell + inset + qreal(y) / cornerSamples);
            const QRectF sample((center - QPointF(radius, radius)) / scale,
                                QSizeF(2 * inset + 1, 2 * inset + 1) / scale);
            EditorRoundedRect(sample, radius / scale, 2 * halfPen / scale)
                .paint(painter, Qt::red, Qt::green);
        }
    }
    painter.end();
    // Each texel holds fill and stroke coverage of one device pixel at a
    // subpixel offset from the corner's centre. Integer translations reuse it.
    const int size = (inset + 1) * cornerSamples + 1;
    QImage table(size, size, QImage::Format_RGB32);
    const auto sample = [cell, inset](int i) {
        const int offset = i + cornerSamples / 2;
        return (offset % cornerSamples) * cell + inset + 1 - offset / cornerSamples;
    };
    for (int y = 0; y < size; ++y) {
        const auto *source = reinterpret_cast<const QRgb *>(samples.constScanLine(sample(y)));
        auto *target = reinterpret_cast<QRgb *>(table.scanLine(y));
        for (int x = 0; x < size; ++x)
            target[x] = source[sample(x)];
    }
    return table;
}
