#include "CurveTransformOverlay.h"
#include "UI/Utils/OverlappingHandleResolver.h"
#include <algorithm>
#include <cmath>

namespace CurveTransform {
    namespace {
        constexpr std::array boundaries{Boundary::C, Boundary::A, Boundary::B, Boundary::D};
    }

    QRectF Overlay::factorHandle() const {
        constexpr QSizeF size(54.0, 24.0);
        const double center = (x[1] + x[2]) * 0.5;
        return {{center - size.width() * 0.5, top + 8.0}, size};
    }

    Hit Overlay::hitTest(QPointF point, bool draggingBoundary) const {
        if (factorHandle().contains(point))
            return {Qt::SizeVerCursor};

        constexpr double hitRadius = 5.0;
        double nearest = hitRadius + 1.0;
        int index = -1;
        for (int i = 0; i < int(x.size()); ++i) {
            const double distance = std::abs(point.x() - x[i]);
            if (distance <= hitRadius && distance < nearest) {
                index = i;
                nearest = distance;
            }
        }
        if (draggingBoundary || index >= 0)
            return {Qt::SizeHorCursor, index};
        if (QRectF(x[1], top, x[2] - x[1], height).normalized().contains(point))
            return {Qt::SizeVerCursor};
        return {};
    }

    void BoundaryDrag::begin(Session &session, const Overlay &overlay, int index, double origin) {
        m_index = index;
        m_origin = origin;
        m_positions = QVector<double>(overlay.x.begin(), overlay.x.end());
        const auto position = m_positions.at(index);
        const auto overlaps = std::ranges::count_if(overlay.x, [position](double candidate) {
            return qFuzzyCompare(candidate + 1.0, position + 1.0);
        });
        m_resolved = overlaps == 1;
        if (m_resolved)
            session.beginBoundaryDrag(boundaries[index]);
    }

    bool BoundaryDrag::update(Session &session, double x, int tick) {
        if (!m_resolved) {
            // When handles coincide, wait for the drag direction to disambiguate them.
            constexpr double dragThreshold = 3.0;
            const double delta = x - m_origin;
            if (std::abs(delta) <= dragThreshold)
                return false;
            const int index = OverlappingHandleResolver::resolve(m_positions, m_index, delta);
            if (index < 0 || index >= int(boundaries.size()))
                return false;
            session.beginBoundaryDrag(boundaries[index]);
            m_resolved = true;
        }
        session.updateBoundaryDrag(tick);
        return true;
    }

    void BoundaryDrag::end(Session &session) {
        session.endBoundaryDrag();
        m_index = -1;
        m_resolved = false;
    }
}
