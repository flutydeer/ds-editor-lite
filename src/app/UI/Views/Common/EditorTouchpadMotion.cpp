#include "EditorTouchpadMotion.h"

#include <cmath>

std::optional<EditorTouchpadMotion::Delta> EditorTouchpadMotion::update(const QPointF &first,
                                                                        const QPointF &second) {
    const QPointF centroid = (first + second) / 2.0;
    const double span = std::hypot(second.x() - first.x(), second.y() - first.y());

    std::optional<Delta> delta;
    if (m_hasReference && span >= kMinSpanUnits && m_span >= kMinSpanUnits)
        delta = Delta{(centroid - m_centroid) * kPixelsPerContactUnit, span / m_span};

    m_centroid = centroid;
    m_span = span;
    m_hasReference = true;
    return delta;
}

void EditorTouchpadMotion::reset() {
    m_hasReference = false;
    m_centroid = {};
    m_span = 0.0;
}
