#pragma once

#include "UI/Views/Common/EditorHandleGeometry.h"
#include "UI/Views/Common/EditorItemGeometry.h"

#include <QPointF>
#include <QRectF>

// Maps the shared handle ring to a clip's visible rectangle and editing policy.
namespace ClipHandleGeometry {
    // The clip's visible rectangle. The handle band lives outside this rect and
    // never covers the clip or its title.
    inline QRectF innerRect(const QRectF &modelRect, const double scale = 1.0) {
        if (scale <= 0.0)
            return {};
        return EditorItemGeometry::clipPaintRect(modelRect, scale);
    }

    inline double innerRadius(const QRectF &modelRect, const double scale = 1.0) {
        const auto inner = innerRect(modelRect, scale);
        if (inner.isEmpty())
            return 0.0;
        return EditorItemGeometry::adaptiveCornerRadius(
            inner, EditorItemGeometry::clipCornerRadius * scale);
    }

    inline QRectF outerRect(const QRectF &modelRect, const double scale = 1.0) {
        return EditorHandleGeometry::outerRect(innerRect(modelRect, scale), scale);
    }

    inline double outerRadius(const QRectF &modelRect, const double scale = 1.0) {
        return EditorHandleGeometry::outerRadius(innerRadius(modelRect, scale), scale);
    }

    inline QRectF gripRect(const QRectF &modelRect, const bool right, const double scale = 1.0) {
        return EditorHandleGeometry::gripRect(innerRect(modelRect, scale), right, scale);
    }

    inline bool frameVisible(const bool touchAffordance, const int selectedClipCount,
                             const bool titleEditing) {
        return EditorHandleGeometry::frameVisible(touchAffordance, selectedClipCount, titleEditing);
    }

    inline bool sideBandContains(const QRectF &modelRect, const QPointF &position,
                                 const double scale = 1.0) {
        return EditorHandleGeometry::sideBandContains(innerRect(modelRect, scale), position, scale);
    }

    inline EditorResizeUtils::HorizontalEdge
        resizeEdgeAt(const QPointF &position, const QRectF &modelRect, const double tolerance,
                     const bool framesActive, const double scale = 1.0) {
        return EditorHandleGeometry::resizeEdgeAt(position, modelRect, innerRect(modelRect, scale),
                                                  tolerance, framesActive, scale);
    }

    // Clip snapshots store their model rectangle in physical scene pixels. The
    // handle rules above work in logical viewport coordinates like NoteHandleGeometry.
    inline QRectF viewportModelRect(const QRectF &modelPhysicalSceneRect,
                                    const QPointF &viewportOffset, const double dpr) {
        if (dpr <= 0.0)
            return {};
        return EditorItemGeometry::scaledRect(modelPhysicalSceneRect, 1.0 / dpr)
            .translated(-viewportOffset);
    }
}
