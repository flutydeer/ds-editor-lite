#include "OverlayScrollBarVisual.h"

#include <QPainter>
#include <algorithm>
#include <utility>

OverlayScrollBarVisual::OverlayScrollBarVisual(QObject *owner, std::function<void()> repaint)
    : m_repaint(std::move(repaint)) {
    const auto bind = [this, owner](QVariantAnimation &animation, qreal &progress) {
        animation.setEasingCurve(QEasingCurve::OutCubic);
        QObject::connect(&animation, &QVariantAnimation::valueChanged, owner,
                         [this, &progress](const QVariant &value) {
                             progress = value.toReal();
                             m_repaint();
                         });
    };
    bind(m_expansionAnimation, m_expansion);
    bind(m_visibilityAnimation, m_visibility);
    m_hideTimer.setSingleShot(true);
    m_hideTimer.setInterval(3000);
    QObject::connect(&m_hideTimer, &QTimer::timeout, owner, [this] {
        m_idleVisible = false;
        updateVisibility();
    });
    initializeAnimation();
}

QRectF OverlayScrollBarVisual::handleRect(Qt::Orientation axis, const QSize &size, int minimum,
                                          int maximum, int page, int value, qreal expansion) {
    if (maximum <= minimum || size.isEmpty())
        return {};
    constexpr int minimumLength = 20;
    const bool horizontal = axis == Qt::Horizontal;
    const auto length = horizontal ? size.width() : size.height();
    const auto available = length - 2 * margin;
    const auto range = qint64(maximum) - minimum;
    const int handle = std::max(minimumLength, int(qint64(available) * page / (range + page)));
    const auto pos = margin + (qint64(available - handle) * (qint64(value) - minimum)) / range;
    const auto outer = (horizontal ? size.height() : size.width()) - 6.0 - 4.0 * expansion;
    const auto breadth = 2.0 + 4.0 * expansion;
    return horizontal ? QRectF(pos, outer, handle, breadth) : QRectF(outer, pos, breadth, handle);
}

void OverlayScrollBarVisual::paintHandle(QPainter &painter, Qt::Orientation axis, const QSize &size,
                                         int minimum, int maximum, int page, int value) const {
    auto tint = m_color;
    tint.setAlpha(qRound(tint.alpha() * (0.25 + 0.10 * m_expansion) * m_visibility));
    if (tint.alpha() == 0)
        return;
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(tint);
    painter.setPen(Qt::NoPen);
    const auto radius = 1 + m_expansion;
    painter.drawRoundedRect(handleRect(axis, size, minimum, maximum, page, value, m_expansion),
                            radius, radius);
}

void OverlayScrollBarVisual::setHovered(bool hovered) {
    if (m_hovered != hovered) {
        m_hovered = hovered;
        updateActivity();
    }
}

void OverlayScrollBarVisual::setHandlePressed(bool pressed) {
    if (m_pressed != pressed) {
        m_pressed = pressed;
        updateActivity();
    }
}

void OverlayScrollBarVisual::updateActivity() {
    const bool active = m_hovered || m_pressed;
    animate(m_expansionAnimation, m_expansion, active, active ? 100 : 300);
    if (active)
        m_hideTimer.stop();
    else
        m_hideTimer.start();
    updateVisibility();
}

void OverlayScrollBarVisual::showActivity() {
    m_idleVisible = true;
    updateVisibility();
    if (!m_hovered && !m_pressed)
        m_hideTimer.start();
}

void OverlayScrollBarVisual::updateVisibility(bool restart) {
    const bool show = m_hovered || m_pressed || m_idleVisible;
    animate(m_visibilityAnimation, m_visibility, show, show ? 100 : 500, restart);
}

void OverlayScrollBarVisual::animate(QVariantAnimation &animation, qreal &progress, bool target,
                                     int duration, bool restart) {
    const qreal end = target ? 1 : 0;
    if (!restart && animation.state() == QAbstractAnimation::Running &&
        animation.endValue().toReal() == end)
        return;
    animation.stop();
    if (qFuzzyCompare(progress, end))
        return;
    const int time = getEffectiveAnimationTime(duration);
    if (time == 0) {
        progress = end;
        m_repaint();
        return;
    }
    animation.setStartValue(progress);
    animation.setEndValue(end);
    animation.setDuration(time);
    animation.start();
}

void OverlayScrollBarVisual::afterSetAnimationEnabled(bool) {
    afterSetTimeScale(animationTimeScale());
}

void OverlayScrollBarVisual::afterSetTimeScale(double) {
    if (m_expansionAnimation.state() == QAbstractAnimation::Running) {
        const bool active = m_hovered || m_pressed;
        animate(m_expansionAnimation, m_expansion, active, active ? 100 : 300, true);
    }
    if (m_visibilityAnimation.state() == QAbstractAnimation::Running)
        updateVisibility(true);
}

void OverlayScrollBarVisual::setHandleColor(const QColor &color) {
    if (m_color != color) {
        m_color = color;
        m_repaint();
    }
}
