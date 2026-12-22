#ifndef NOTEHANDLEGEOMETRY_H
#define NOTEHANDLEGEOMETRY_H

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/Common/EditorHandleGeometry.h"
#include "UI/Views/Common/EditorItemGeometry.h"

#include <QPointF>
#include <QRectF>

// Maps the shared handle ring to a note's visible rectangle and editing policy.
namespace NoteHandleGeometry {
    // The note's visible rectangle - the same inset the body itself is painted with.
    inline QRectF visualRect(const QRectF &modelRect, const double scale = 1.0) {
        if (scale <= 0.0)
            return {};
        return EditorItemGeometry::notePaintRect(modelRect, scale);
    }

    // The hole: exactly the note's visible rectangle, so the hole's edge lands
    // right on the note's edge.
    inline QRectF innerRect(const QRectF &modelRect, const double scale = 1.0) {
        return visualRect(modelRect, scale);
    }

    // The hole's corner radius matches the note's own, so the band never leaves a
    // notch at the note's corners.
    inline double innerRadius(const QRectF &modelRect, const double scale = 1.0) {
        const auto inner = innerRect(modelRect, scale);
        if (inner.isEmpty())
            return 0.0;
        return EditorItemGeometry::adaptiveCornerRadius(
            inner, EditorItemGeometry::noteCornerRadius * scale);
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

    // Show handles only for tools that can move and resize a note.
    inline bool toolAllowsHandles(const EditorViewGlobal::PianoRollEditMode mode) {
        return mode == EditorViewGlobal::Select || mode == EditorViewGlobal::IntervalSelect ||
               mode == EditorViewGlobal::DrawNote;
    }

    // Ring visibility contract: the ring appears only for touch (a finger has no
    // hover cursor), when exactly one note is selected, the current tool is a note
    // tool, and that note has no inline lyric editing open.
    inline bool frameVisible(const bool touchAffordance, const int selectedNoteCount,
                             const EditorViewGlobal::PianoRollEditMode mode,
                             const bool inlineEditing) {
        return EditorHandleGeometry::frameVisible(touchAffordance, selectedNoteCount,
                                                  inlineEditing) &&
               toolAllowsHandles(mode);
    }

    inline bool sideBandContains(const QRectF &modelRect, const QPointF &position,
                                 const double scale = 1.0) {
        return EditorHandleGeometry::sideBandContains(innerRect(modelRect, scale), position, scale);
    }

    inline EditorResizeUtils::HorizontalEdge
        resizeEdgeAt(const QPointF &localPos, const QRectF &modelRect, const double tolerance,
                     const bool framesActive, const double scale = 1.0) {
        return EditorHandleGeometry::resizeEdgeAt(localPos, modelRect, innerRect(modelRect, scale),
                                                  tolerance, framesActive, scale);
    }
}

#endif // NOTEHANDLEGEOMETRY_H
