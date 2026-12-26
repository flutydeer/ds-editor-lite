#include "EditorPanGlide.h"
#include "EditorGlideTiming.h"
#include "EditorTouchTarget.h"

#include <lite/Support/ObjectContext.h>

#include <QQuickItem>
#include <cmath>

EditorPanGlide::EditorPanGlide(EditorTouchTarget *target, QQuickItem *surface)
    : m_target(target), m_surface(surface) {
    m_timer.setTimerType(Qt::PreciseTimer);
    ObjectContext::connect(&m_timer, &QTimer::timeout, &m_timer, [this] { advance(); });
}

void EditorPanGlide::start(QPointF velocity, Qt::Orientations blocked) {
    if (!m_surface || !m_target)
        return;
    m_velocity = velocity;
    m_clock.start();
    m_timer.start(editorGlideIntervalMs(m_surface, 16));
    stopAxes(blocked);
}

void EditorPanGlide::stop() {
    m_timer.stop();
    m_velocity = {};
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
    const auto blocked = m_target->panTouchViewportBy(m_velocity * dt, Qt::ScrollMomentum);
    m_velocity *= std::exp(-decayPerSecond * dt);
    stopAxes(blocked);
}
