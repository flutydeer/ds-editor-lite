#pragma once

#include "CurveTransformSession.h"
#include <QRectF>
#include <Qt>
#include <array>

namespace CurveTransform {
    struct Hit {
        Qt::CursorShape cursor = Qt::ArrowCursor;
        int boundary = -1;
    };

    // C and D delimit the shoulders. A and B enclose the adjustable range.
    struct Overlay {
        std::array<double, 4> x;
        double top;
        double height;
        static constexpr double strokeWidth = 1.5;
        static constexpr double handleRadius = 4.0;

        [[nodiscard]] QRectF factorHandle() const;
        [[nodiscard]] Hit hitTest(QPointF point, bool draggingBoundary = false) const;
        [[nodiscard]] bool outside(double position) const {
            return position < x.front() || position > x.back();
        }
    };

    template <typename MapTick>
    Overlay overlay(const Bounds &bounds, double top, double height, MapTick map) {
        return {{map(bounds.c), map(bounds.a), map(bounds.b), map(bounds.d)}, top, height};
    }

    class BoundaryDrag {
    public:
        bool active() const { return m_index >= 0; }
        void begin(Session &session, const Overlay &overlay, int index, double origin);
        bool update(Session &session, double x, int tick);
        void end(Session &session);

    private:
        QVector<double> m_positions;
        double m_origin = 0;
        int m_index = -1;
        bool m_resolved = false;
    };
}
