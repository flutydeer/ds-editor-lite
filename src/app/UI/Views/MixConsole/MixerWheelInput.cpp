#include "MixerWheelInput.h"
#include <QWheelEvent>
#include <algorithm>

MixerWheelInput::MixerWheelInput(QObject *parent) : QObject(parent) {
    m_wheel.setScrollTarget(
        Qt::Horizontal,
        {
            .value = [this] { return m_viewport ? m_viewport->property("contentX").toReal() : 0.; },
            .setValue =
                [this](double value) {
                    if (m_viewport)
                        m_viewport->setProperty("contentX", value);
                },
            .boundedValue = [this](double value) { return std::clamp(value, 0., limit()); },
            .step = [this] { return m_viewport ? m_viewport->width() * 0.15 : 0.; },
            .canScroll = [this] { return limit() > 0.; },
        });
}

void MixerWheelInput::setViewport(QQuickItem *viewport) {
    if (m_viewport == viewport)
        return;
    m_wheel.stop();
    if (m_viewport)
        m_viewport->removeEventFilter(this);
    m_viewport = viewport;
    if (viewport)
        viewport->installEventFilter(this);
    emit viewportChanged();
}

qreal MixerWheelInput::limit() const {
    return m_viewport
               ? std::max(0., m_viewport->property("contentWidth").toReal() - m_viewport->width())
               : 0.;
}

void MixerWheelInput::stop() {
    m_wheel.stop();
}

bool MixerWheelInput::eventFilter(QObject *object, QEvent *event) {
    if (object != m_viewport || event->type() != QEvent::Wheel)
        return QObject::eventFilter(object, event);
    auto *wheel = static_cast<QWheelEvent *>(event);
    if (wheel->modifiers() != Qt::NoModifier)
        return false;
    QMetaObject::invokeMethod(m_viewport, "cancelFlick");
    return m_wheel.handleWheel(wheel, WheelInputController::Action::HorizontalScroll,
                               WheelInput::dominantAxis(wheel));
}
