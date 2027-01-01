#ifndef DRAWCURVEEDITUTILS_H
#define DRAWCURVEEDITUTILS_H

#include <QList>
#include <QPoint>
#include <Qt>

#include <functional>
#include <optional>
#include <utility>

class DrawCurve;

namespace DrawCurveEditUtils {
    enum class StrokeMode { None, Draw, Erase, Trace };
    [[nodiscard]] StrokeMode strokeMode(Qt::MouseButton button, bool erasing, bool tracing);

    using ValueProvider = std::function<std::optional<int>(int)>;

    class GeneratedCurveSnapshot {
    public:
        GeneratedCurveSnapshot() = default;
        ~GeneratedCurveSnapshot();

        GeneratedCurveSnapshot(const GeneratedCurveSnapshot &) = delete;
        GeneratedCurveSnapshot &operator=(const GeneratedCurveSnapshot &) = delete;

        void capture(const QList<DrawCurve *> &curves);
        void clear();
        [[nodiscard]] std::optional<int> valueAt(int tick) const;

    private:
        QList<DrawCurve *> m_curves;
    };

    struct StrokeState {
        QPoint mouseDownPosition;
        DrawCurve *editingCurve = nullptr;
        bool drawOnInterval = false;
        bool newCurveCreated = false;
    };

    [[nodiscard]] std::pair<int, int> strokeTickRange(int previousTick, int currentTick);
    [[nodiscard]] StrokeState beginStroke(const QList<DrawCurve *> &curves,
                                          const QPoint &mouseDownPosition);
    // A rejected update invalidates the entire stroke, including earlier preview events.
    [[nodiscard]] std::optional<bool> updateStroke(QList<DrawCurve *> &curves, StrokeState &state,
                                                   const QPoint &previousPosition,
                                                   const QPoint &currentPosition,
                                                   const ValueProvider &valueAtTick);
    [[nodiscard]] std::optional<int> generatedValueAt(const QList<DrawCurve *> &curves, int tick);
}

#endif // DRAWCURVEEDITUTILS_H
