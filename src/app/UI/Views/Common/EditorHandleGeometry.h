#pragma once

#include "UI/Views/Common/EditorGeometry.h"
#include "UI/Views/Common/EditorResizeUtils.h"

#include <QPointF>
#include <QRectF>

#include <algorithm>

// Shared geometry and painting for the touch resize handle ring.
//
// Shape contract: the ring is a rounded rectangle with a hole punched out of the
// middle. The hole's four edges coincide with the target's visible paint rect
// (notePaintRect or clipPaintRect), so the whole band lies outside the target and
// only the outer edge gets a thin outline. The inner edge is finished by the
// target's own border.
//
// The left/right vertical bands are the finger resize handles and are much
// thicker than the top/bottom horizontal caps. The caps only close the frame and
// stay thin so they barely reach into neighbouring rows. Each vertical band
// carries a centered grip indicator line.
//
// Callers pass rectangles and points in one coordinate space per call. `scale`
// scales only the band and stroke thickness, matching the target's paint-rect
// inset. The inner rect is the target's paint rect in that same space.
namespace EditorHandleGeometry {
    inline constexpr double sideBandWidth = 16.0;
    inline constexpr double capBandWidth = 2.0;
    inline constexpr double outlineWidth = 1.0;
    inline constexpr double gripWidth = 1.0;
    inline constexpr double gripHeightRatio = 1.0 / 3.0;
    inline constexpr double grabExpansion = sideBandWidth;

    inline QRectF outerRect(const QRectF &innerRect, const double scale = 1.0) {
        if (innerRect.isEmpty() || scale <= 0.0)
            return {};
        const auto side = sideBandWidth * scale;
        const auto cap = capBandWidth * scale;
        return innerRect.adjusted(-side, -cap, side, cap);
    }

    inline double outerRadius(const double innerRadius, const double scale = 1.0) {
        return innerRadius + capBandWidth * scale;
    }

    inline QRectF gripRect(const QRectF &innerRect, const bool right, const double scale = 1.0) {
        const auto outer = outerRect(innerRect, scale);
        if (outer.isEmpty())
            return {};
        const auto centerX = right ? (innerRect.right() + outer.right()) * 0.5
                                   : (outer.left() + innerRect.left()) * 0.5;
        const auto width = gripWidth * scale;
        const auto height = outer.height() * gripHeightRatio;
        return {centerX - width * 0.5, outer.center().y() - height * 0.5, width, height};
    }

    inline bool frameVisible(const bool touchAffordance, const int selectedCount,
                             const bool editing) {
        return touchAffordance && selectedCount == 1 && !editing;
    }

    // Only the left/right bands are handles. The top/bottom caps must not steal
    // presses from the target or the neighbouring row.
    inline bool sideBandContains(const QRectF &innerRect, const QPointF &position,
                                 const double scale = 1.0) {
        const auto outer = outerRect(innerRect, scale);
        if (outer.isEmpty() || !outer.contains(position))
            return false;
        return position.x() <= innerRect.left() || position.x() >= innerRect.right();
    }

    // With framesActive the grab zone is the band area outside the target union
    // the existing tolerance area inside it. The side bands are checked first so
    // a narrow target's right band is not swallowed by the wider left touch
    // tolerance. With framesActive false this is the original pure tolerance
    // test, point-for-point unchanged.
    inline EditorResizeUtils::HorizontalEdge
        resizeEdgeAt(const QPointF &position, const QRectF &modelRect, const QRectF &innerRect,
                     const double tolerance, const bool framesActive, const double scale = 1.0) {
        if (framesActive && sideBandContains(innerRect, position, scale))
            return position.x() <= innerRect.center().x()
                       ? EditorResizeUtils::HorizontalEdge::Left
                       : EditorResizeUtils::HorizontalEdge::Right;
        const auto expansion = framesActive ? grabExpansion * scale : 0.0;
        return EditorResizeUtils::horizontalEdgeAt(position.x() - modelRect.left(),
                                                   modelRect.width(), tolerance, expansion);
    }

    // Paint one handle ring. `innerPhysicalRect` and `innerRadius` are physical
    // pixels. `gripCameraX` is the raster-camera offset for the grip line only.
    inline void paint(QVector<EditorSolidVertex> &vertices, const QRectF &innerPhysicalRect,
                      const double innerRadius, const double scale, const QColor &fill,
                      const QColor &border, const QColor &gripColor,
                      const double gripCameraX = 0.0) {
        const auto outer = outerRect(innerPhysicalRect, scale);
        if (outer.isEmpty())
            return;
        EditorGeometry::appendRoundedRectRing(vertices, innerPhysicalRect, innerRadius,
                                              sideBandWidth * scale, capBandWidth * scale, fill,
                                              0.5);

        const auto outlineInset = outlineWidth * scale * 0.5;
        EditorGeometry::appendRoundedRectStroke(
            vertices, outer.adjusted(outlineInset, outlineInset, -outlineInset, -outlineInset),
            std::max(0.0, outerRadius(innerRadius, scale) - outlineInset), outlineWidth * scale,
            border);

        for (const auto right : {false, true}) {
            const auto grip = gripRect(innerPhysicalRect, right, scale);
            if (grip.isEmpty())
                continue;
            EditorGeometry::appendAntialiasedVerticalLine(vertices, grip.center().x(), grip.top(),
                                                          grip.bottom(), grip.width(), gripColor,
                                                          gripCameraX);
        }
    }
}
