#pragma once

#include <QElapsedTimer>
#include <QPointer>
#include <QPointF>
#include <QTimer>
#include <functional>

class QQuickItem;
class QWheelEvent;

// Touch and touchpad flicks share the same decay and boundary handoff.
class EditorPanGlide final {
public:
    using Pan = std::function<Qt::Orientations(QPointF delta)>;
    using RunningChanged = std::function<void(bool running)>;
    explicit EditorPanGlide(Pan pan, RunningChanged runningChanged = {});
    // Deltas and velocities describe the movement of the content with the fingers.
    void trackScroll(QQuickItem *surface, QPointF delta, const QWheelEvent &event,
                     Qt::Orientations blocked);
    void start(QQuickItem *surface, QPointF velocity, Qt::Orientations blocked);
    void stop();
    [[nodiscard]] bool running() const;
    [[nodiscard]] bool horizontal() const;

private:
    void advance();
    void stopAxes(Qt::Orientations axes);

    Pan m_pan;
    QPointer<QQuickItem> m_surface;
    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_lastPanMs = -1;
    QPointF m_velocity;
    RunningChanged m_runningChanged;
};
