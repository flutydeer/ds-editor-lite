#include "EditorWheelController.h"

#include "EditorTouchTarget.h"
#include "EditorTouchpadPointerSource.h"
#include "EditorViewportController.h"

#include <QInputDevice>
#include <QNativeGestureEvent>
#include <QObject>
#include <QQuickItem>
#include <QWheelEvent>
#include <QTouchEvent>

EditorWheelController::EditorWheelController(EditorViewportController *viewport,
                                             EditorTouchTarget *touchTarget,
                                             QQuickItem *surface)
    : m_viewport(viewport), m_touchTarget(touchTarget), m_surface(surface),
      m_input(&m_ownedInput) {
    const auto installScrollTarget = [this](const Qt::Orientation orientation,
                                            const double viewportFraction) {
        const auto pan = [this, orientation](double step, Qt::ScrollPhase phase) {
            panBy(orientation, step, phase);
        };
        m_input->setScrollTarget(
            orientation,
            {
                .value =
                    [this, orientation] {
                        const auto offset = m_viewport->boundedOffset();
                        return orientation == Qt::Horizontal ? offset.x() : offset.y();
                    },
                .setValue =
                    [this, orientation](const double value) {
                        auto offset = m_viewport->boundedOffset();
                        if (orientation == Qt::Horizontal)
                            offset.setX(value);
                        else
                            offset.setY(value);
                        m_viewport->setOffset(offset);
                    },
                .boundedValue =
                    [this, orientation](const double value) {
                        return static_cast<double>(qBound(
                            0, qRound(value), qRound(m_viewport->maximumOffset(orientation))));
                    },
                .step =
                    [this, orientation, viewportFraction] {
                        const auto size = m_viewport->viewportSize();
                        return (orientation == Qt::Horizontal ? size.width() : size.height()) *
                               viewportFraction;
                    },
                .canScroll = [] { return true; },
                .panBy = pan,
            });
    };
    installScrollTarget(Qt::Horizontal, 0.2);
    installScrollTarget(Qt::Vertical, 0.15);

    m_input->setZoomTarget(Qt::Horizontal,
                           {
                               .value = [this] { return m_viewport->horizontalScale(); },
                               .setValueAt =
                                   [this](const double value, const double anchor) {
                                       m_viewport->setScale(
                                           value, m_viewport->verticalScale(),
                                           {anchor, m_viewport->viewportSize().height() * 0.5});
                                   },
                               .boundedValue =
                                   [this](const double value) {
                                       return m_viewport->boundedScale(Qt::Horizontal, value);
                                   },
                               .step = 0.4,
                           });
    m_input->setZoomTarget(Qt::Vertical,
                           {
                               .value = [this] { return m_viewport->verticalScale(); },
                               .setValueAt =
                                   [this](const double value, const double anchor) {
                                       m_viewport->setScale(
                                           m_viewport->horizontalScale(), value,
                                           {m_viewport->viewportSize().width() * 0.5, anchor});
                                   },
                               .boundedValue =
                                   [this](const double value) {
                                       return m_viewport->boundedScale(Qt::Vertical, value);
                                   },
                               .step = 0.3,
                           });

    initialize();
}

EditorWheelController::EditorWheelController(EditorTouchTarget *touchTarget,
                                             WheelInputController &viewInput,
                                             QQuickItem *surface)
    : m_viewport(nullptr), m_touchTarget(touchTarget), m_surface(surface),
      m_input(&viewInput) {
    initialize();
}

void EditorWheelController::initialize() {
    EditorTouchpadPointerSource::addSurface(m_surface);
    m_clock.start();
}

bool EditorWheelController::handleWheel(QWheelEvent *event) {
    return routeWheel(event, WheelInputController::Action::Automatic);
}

bool EditorWheelController::handleTouchpadEvent(QEvent *event) {
    if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide) {
        cancelGesture();
        return false;
    }
    if (event->type() != QEvent::TouchBegin && event->type() != QEvent::TouchUpdate &&
        event->type() != QEvent::TouchEnd && event->type() != QEvent::TouchCancel)
        return false;
    const auto *touch = static_cast<QTouchEvent *>(event);
    if (touch->deviceType() != QInputDevice::DeviceType::TouchPad)
        return false;

    if (event->type() == QEvent::TouchBegin || m_touchpadDevice != touch->pointingDevice()) {
        m_touchpadGesture.cancelled();
        m_touchpadDevice = touch->pointingDevice();
    }
    if (event->type() == QEvent::TouchCancel) {
        m_touchpadGesture.cancelled();
        stop();
        if (m_viewport)
            m_viewport->cancelPan();
        event->accept();
        return true;
    }

    // Observe the existing gesture machine's axis decision only. Native mouse,
    // wheel and pinch events own every action generated by these contacts.
    const auto timestamp = now();
    QList<int> activeIds;
    for (const auto &point : touch->points()) {
        if (point.state() == QEventPoint::State::Released) {
            m_touchpadGesture.released(point.id(), point.position(), timestamp);
            continue;
        }
        if (point.state() == QEventPoint::State::Unknown)
            continue;
        activeIds.append(point.id());
        if (point.state() == QEventPoint::State::Pressed ||
            !m_touchpadGesture.tracksPoint(point.id()))
            m_touchpadGesture.pressed(point.id(), point.position(), timestamp, true);
        else if (point.state() == QEventPoint::State::Updated)
            m_touchpadGesture.moved(point.id(), point.position(), timestamp);
    }
    m_touchpadGesture.flushNavigation(timestamp);
    m_touchpadGesture.syncActivePoints(activeIds);
    if (m_nativeZoomActive && m_zoomDevice == m_touchpadDevice) {
        m_zoomUsesContacts = true;
        applyPendingZoom();
    }
    // Accept the begin so Qt continues delivering the contacts needed to choose an axis.
    event->accept();
    return true;
}

void EditorWheelController::beginNativeZoom(const QPointingDevice *device) {
    stopPan();
    m_touchTarget->stopTouchViewportAnimation();
    m_nativeZoomActive = true;
    m_zoomDevice = device;
    // The pad source reports the scale without saying which axis it acts on, so it
    // publishes the axis it read from the contact geometry alongside the events.
    m_zoomUsesPad = device && device == EditorTouchpadPointerSource::deviceIdentity();
    m_zoomUsesContacts =
        !m_zoomUsesPad && device == m_touchpadDevice && m_touchpadGesture.activePointCount() > 0;
    m_zoomAxes = m_zoomUsesPad
                     ? EditorTouchpadPointerSource::currentZoomAxes()
                     : (m_zoomUsesContacts ? m_touchpadGesture.zoomAxes() : Qt::Orientations{});
    m_pendingZoomFactor = 1.0;
}

void EditorWheelController::applyPendingZoom() {
    if (!m_nativeZoomActive)
        return;
    if (m_zoomUsesPad)
        m_zoomAxes = EditorTouchpadPointerSource::currentZoomAxes();
    if (!m_zoomAxes) {
        // Platforms without raw contacts retain native uniform zoom. When
        // contacts are available, wait for the shared threshold before scaling.
        if (m_zoomUsesContacts)
            m_zoomAxes = m_touchpadGesture.zoomAxes();
        else if (m_pendingZoomFactor != 1.0)
            m_zoomAxes = Qt::Horizontal | Qt::Vertical;
    }
    if (!m_zoomAxes || m_pendingZoomFactor == 1.0)
        return;
    zoomBy(m_pendingZoomFactor);
    m_pendingZoomFactor = 1.0;
}

void EditorWheelController::zoomBy(const double factor) {
    m_touchTarget->zoomTouchViewportBy(m_zoomAxes.testFlag(Qt::Horizontal) ? factor : 1.0,
                                       m_zoomAxes.testFlag(Qt::Vertical) ? factor : 1.0,
                                       m_zoomAnchor);
}

bool EditorWheelController::handleNativeGesture(QNativeGestureEvent *event) {
    if (!event || !m_touchTarget || !m_surface)
        return false;
    switch (event->gestureType()) {
        case Qt::BeginNativeGesture:
            // A pinch takes the viewport over: glides and wheel-driven motion
            // stop, the same handoff a two-finger touch gesture performs.
            beginNativeZoom(event->pointingDevice());
            return true;
        case Qt::ZoomNativeGesture: {
            const auto factor = event->value() + 1.0;
            if (factor <= 0.0)
                return true;
            if (!m_nativeZoomActive || m_zoomDevice != event->pointingDevice())
                beginNativeZoom(event->pointingDevice());
            m_zoomAnchor = m_surface->mapFromGlobal(event->globalPosition());
            m_pendingZoomFactor *= factor;
            applyPendingZoom();
            return true;
        }
        case Qt::EndNativeGesture:
            // Zoom stops with the fingers: only panning coasts.
            m_nativeZoomActive = false;
            m_pendingZoomFactor = 1.0;
            return true;
        default:
            return false;
    }
}

bool EditorWheelController::horizontalScale(QWheelEvent *event) {
    return routeWheel(event, WheelInputController::Action::HorizontalZoom, Qt::Vertical);
}

bool EditorWheelController::verticalScale(QWheelEvent *event) {
    return routeWheel(event, WheelInputController::Action::VerticalZoom, Qt::Vertical);
}

bool EditorWheelController::horizontalScroll(QWheelEvent *event) {
    const auto source = event->modifiers() == Qt::ShiftModifier ? Qt::Vertical : Qt::Horizontal;
    return routeWheel(event, WheelInputController::Action::HorizontalScroll, source);
}

bool EditorWheelController::verticalScroll(QWheelEvent *event) {
    return routeWheel(event, WheelInputController::Action::VerticalScroll, Qt::Vertical);
}

bool EditorWheelController::routeWheel(QWheelEvent *event, WheelInputController::Action action,
                                       std::optional<Qt::Orientation> sourceAxis) {
    using Action = WheelInputController::Action;
    const auto resolved = m_input->resolveAction(event, action);
    const bool direct = WheelInput::isDirectScroll(event);
    if (!direct || (resolved != Action::HorizontalScroll && resolved != Action::VerticalScroll)) {
        stopPan();
        if (m_viewport)
            m_viewport->cancelPan();
        m_horizontalGestureActive = direct && resolved == Action::HorizontalZoom &&
                                    event->phase() != Qt::ScrollEnd &&
                                    event->phase() != Qt::NoScrollPhase;
    } else if (event->phase() == Qt::ScrollBegin ||
               (m_touchTarget && m_touchTarget->panGlide().running())) {
        stopPan();
        m_input->stop();
    }
    return m_input->handleWheel(event, resolved, sourceAxis);
}

void EditorWheelController::panBy(Qt::Orientation axis, double step, Qt::ScrollPhase phase) {
    // Measure the actual routed movement. Shift, a dominant axis and a
    // single-axis surface can all change the direction of the original delta.
    const auto delta = axis == Qt::Horizontal ? QPointF(step, 0) : QPointF(0, step);
    const auto blocked = m_viewport->panBy(delta, phase);
    const auto timestamp = now();
    m_horizontalGestureActive |= axis == Qt::Horizontal && step != 0;
    switch (phase) {
        case Qt::ScrollBegin:
            m_lastPanMs = timestamp;
            break;
        case Qt::ScrollUpdate: {
            const auto elapsed = timestamp - m_lastPanMs;
            if (m_lastPanMs >= 0 && elapsed > 0) {
                constexpr double smoothing = 0.55;
                m_panVelocity =
                    m_panVelocity * smoothing - delta * ((1.0 - smoothing) * 1000.0 / elapsed);
            }
            m_lastPanMs = timestamp;
            break;
        }
        case Qt::ScrollMomentum:
            m_systemMomentum = true;
            break;
        case Qt::ScrollEnd:
            if (m_touchTarget && !m_systemMomentum)
                m_touchTarget->panGlide().start(m_panVelocity, blocked);
            m_panVelocity = {};
            m_lastPanMs = -1;
            m_horizontalGestureActive = false;
            m_systemMomentum = false;
            break;
        case Qt::NoScrollPhase:
            stopPan();
            break;
    }
}

void EditorWheelController::stopPan() {
    if (m_touchTarget)
        m_touchTarget->panGlide().stop();
    m_panVelocity = {};
    m_lastPanMs = -1;
    m_horizontalGestureActive = false;
    m_systemMomentum = false;
}

void EditorWheelController::stop() {
    stopPan();
    m_nativeZoomActive = false;
    m_pendingZoomFactor = 1.0;
    m_input->stop();
}

bool EditorWheelController::isHorizontalNavigationActive() const {
    return m_input->isHorizontalAnimating() || m_horizontalGestureActive ||
           (m_touchTarget && m_touchTarget->panGlide().horizontal()) ||
           (m_nativeZoomActive && m_zoomAxes.testFlag(Qt::Horizontal));
}

void EditorWheelController::cancelGesture() {
    m_touchpadGesture.cancelled();
    m_touchpadDevice = nullptr;
    stop();
}

qint64 EditorWheelController::now() const {
    return m_clock.elapsed();
}
