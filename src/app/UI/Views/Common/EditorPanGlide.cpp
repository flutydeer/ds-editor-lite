#include "EditorPanGlide.h"
#include "EditorGlideTiming.h"

#include <lite/GUI/Controls/WheelInputController.h>
#include <lite/Support/ObjectContext.h>

#include <QQuickItem>
#include <QWheelEvent>
#include <cmath>
#include <utility>

EditorPanGlide::EditorPanGlide(Pan pan, RunningChanged runningChanged)
    : m_pan(std::move(pan)), m_runningChanged(std::move(runningChanged)) {
    m_clock.start();
    m_timer.setTimerType(Qt::PreciseTimer);
    ObjectContext::connect(&m_timer, &QTimer::timeout, &m_timer, [this] { advance(); });
}

void EditorPanGlide::trackScroll(QQuickItem *surface, QPointF delta, const QWheelEvent &event,
                                 Qt::Orientations blocked) {
    if (!WheelInput::isTouchpadScroll(&event)) {
        stop();
        return;
    }
    // Use sample times even when the GUI thread delivers several updates at once.
    const auto now = event.timestamp() ? qint64(event.timestamp()) : m_clock.elapsed();
    constexpr qint64 maxPauseMs = 100;
    const auto elapsed = now - m_lastPanMs;
    const bool recent = m_lastPanMs >= 0 && elapsed >= 0 && elapsed <= maxPauseMs;
    switch (event.phase()) {
        case Qt::ScrollBegin:
            stop();
            m_lastPanMs = now;
            break;
        case Qt::ScrollUpdate:
            if (running() || !recent)
                stop();
            else if (elapsed > 0) {
                constexpr double smoothing = 0.55;
                m_velocity =
                    m_velocity * smoothing + delta * ((1.0 - smoothing) * 1000.0 / elapsed);
            }
            m_lastPanMs = now;
            break;
        case Qt::ScrollEnd:
            if (recent)
                start(surface, m_velocity, blocked);
            else
                stop();
            break;
        case Qt::ScrollMomentum:
        case Qt::NoScrollPhase:
            // An OS momentum stream already supplies its own coast.
            stop();
            break;
    }
}

void EditorPanGlide::start(QQuickItem *surface, QPointF velocity, Qt::Orientations blocked) {
    stop();
    if (!surface)
        return;
    m_surface = surface;
    m_velocity = velocity;
    m_clock.start();
    m_timer.start(editorGlideIntervalMs(m_surface, 16));
    stopAxes(blocked);
    if (m_runningChanged)
        m_runningChanged(running());
}

void EditorPanGlide::stop() {
    const bool wasRunning = running();
    m_timer.stop();
    m_lastPanMs = -1;
    m_velocity = {};
    if (wasRunning && m_runningChanged)
        m_runningChanged(false);
}

bool EditorPanGlide::running() const {
    return m_timer.isActive();
}

bool EditorPanGlide::horizontal() const {
    return running() && std::abs(m_velocity.x()) >= 0.5;
}

void EditorPanGlide::stopAxes(Qt::Orientations axes) {
    if (axes.testFlag(Qt::Horizontal))
        m_velocity.setX(0);
    if (axes.testFlag(Qt::Vertical))
        m_velocity.setY(0);
    constexpr double stopSpeed = 20.0;
    if (std::hypot(m_velocity.x(), m_velocity.y()) < stopSpeed)
        stop();
}

void EditorPanGlide::advance() {
    if (!m_surface || !quickItemWindowVisible(m_surface)) {
        stop();
        return;
    }
    const auto dt = m_clock.restart() / 1000.0;
    if (dt <= 0)
        return;
    constexpr double decayPerSecond = 3.6;
    const auto blocked = m_pan(m_velocity * dt);
    m_velocity *= std::exp(-decayPerSecond * dt);
    stopAxes(blocked);
}
