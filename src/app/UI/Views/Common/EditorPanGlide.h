#pragma once

#include <QElapsedTimer>
#include <QPointer>
#include <QPointF>
#include <QTimer>

class EditorTouchTarget;
class QQuickItem;

// Touch and touchpad flicks share the same decay and boundary handoff.
class EditorPanGlide final {
public:
    EditorPanGlide(EditorTouchTarget *target, QQuickItem *surface);
    void start(QPointF velocity, Qt::Orientations blocked);
    void stop();
    [[nodiscard]] bool running() const;
    [[nodiscard]] bool horizontal() const;

private:
    void advance();
    void stopAxes(Qt::Orientations axes);

    EditorTouchTarget *m_target;
    QPointer<QQuickItem> m_surface;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QPointF m_velocity;
};
