#pragma once

#include "EditorItemGeometry.h"

#include <QColor>
#include <QImage>

class QPainter;

// The bounds follow the center of the stroke. All dimensions use the same units,
// including when a device-scaled shape is passed to the scene graph.
struct EditorRoundedRect {
    EditorRoundedRect(const QRectF &bounds, qreal radius, qreal penWidth)
        : bounds(bounds), radius(EditorItemGeometry::adaptiveCornerRadius(bounds, radius)),
          halfPen(std::max(0.0, penWidth * 0.5)) {
    }

    const QRectF bounds;
    const qreal radius;
    const qreal halfPen;

    static constexpr qreal selectionRadius = 6.0;
    static constexpr qreal selectionWidth = 1.5;

    static EditorRoundedRect selection(const QRectF &rect, qreal scale = 1.0) {
        return {rect, selectionRadius * scale, selectionWidth * scale};
    }

    void paint(QPainter &painter, const QColor &fill, const QColor &border) const;
    void paintFill(QPainter &painter, const QColor &fill) const;
    void paintBorder(QPainter &painter, const QColor &border) const;

    static constexpr int cornerSamples = 8;
    static bool canSampleCorner(float halfWidth, float halfHeight, float radius, float halfPen);
    static QImage cornerCoverage(qreal radius, qreal halfPen, qreal scale);
};
