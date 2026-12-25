#include "EditorWheelController.h"

#include "EditorGlideTiming.h"
#include "EditorTouchTarget.h"
#include "EditorTouchpadPointerSource.h"
#include "EditorViewportController.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/Support/ObjectContext.h>

#include <QInputDevice>
#include <QNativeGestureEvent>
#include <QObject>
#include <QQuickItem>
#include <QWheelEvent>
#include <QTouchEvent>

#include <cmath>
#include <utility>

namespace {
    // The glide constants the two-finger touch pan uses (EditorTouchController):
    // frame interval, exponential decay per second, and the pan speed below
    // which a glide stops. The touchpad shares them, so every finger-free
    // glide has the same feel.
    constexpr int glideIntervalMs = 16;
    constexpr double glideDecayPerSecond = 3.6;
    constexpr double panGlideStopSpeed = 20.0;
    // Weight kept on the previous velocity estimate, the same smoothing the
    // touch pan uses.
    constexpr double velocitySmoothing = 0.55;
} // namespace

EditorWheelController::EditorWheelController(EditorViewportController *viewport,
                                             EditorTouchTarget *touchTarget,
                                             QQuickItem *surface)
    : m_viewport(viewport), m_touchTarget(touchTarget), m_surface(surface),
      m_input(&m_ownedInput) {
    const auto installScrollTarget = [this](const Qt::Orientation orientation,
                                            const double viewportFraction) {
        m_input->setScrollTarget(
            orientation,
            {
                .value =
                    [this, orientation] {
                        return orientation == Qt::Horizontal ? m_viewport->horizontalOffset()
                                                             : m_viewport->verticalOffset();
                    },
                .setValue =
                    [this, orientation](const double value) {
                        auto offset = m_viewport->offset();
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

    initializeGlide();
}

EditorWheelController::EditorWheelController(EditorTouchTarget *touchTarget,
                                             WheelInputController &viewInput,
                                             QQuickItem *surface)
    : m_viewport(nullptr), m_touchTarget(touchTarget), m_surface(surface),
      m_input(&viewInput) {
    initializeGlide();
}

void EditorWheelController::initializeGlide() {
    EditorTouchpadPointerSource::addSurface(m_surface);
    m_clock.start();
    m_glideTimer.setInterval(glideIntervalMs);
    m_glideTimer.setTimerType(Qt::PreciseTimer);
    ObjectContext::connect(&m_glideTimer, &QTimer::timeout, &m_glideTimer,
                           [this] { onGlideFrame(); });
}

bool EditorWheelController::handleWheel(QWheelEvent *event) {
    noteWheelInput(event, m_input->resolveAction(event, WheelInputController::Action::Automatic));
    return m_input->handleWheel(event);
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
        if (m_zoomDevice == touch->pointingDevice())
            stop();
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
    stopPanGlide();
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
    noteWheelInput(event, WheelInputController::Action::HorizontalZoom);
    return m_input->handleWheel(event, WheelInputController::Action::HorizontalZoom, Qt::Vertical);
}

bool EditorWheelController::verticalScale(QWheelEvent *event) {
    noteWheelInput(event, WheelInputController::Action::VerticalZoom);
    return m_input->handleWheel(event, WheelInputController::Action::VerticalZoom, Qt::Vertical);
}

bool EditorWheelController::horizontalScroll(QWheelEvent *event) {
    noteWheelInput(event, WheelInputController::Action::HorizontalScroll);
    const auto sourceAxis = event->modifiers() == Qt::ShiftModifier ? Qt::Vertical : Qt::Horizontal;
    return m_input->handleWheel(event, WheelInputController::Action::HorizontalScroll, sourceAxis);
}

bool EditorWheelController::verticalScroll(QWheelEvent *event) {
    noteWheelInput(event, WheelInputController::Action::VerticalScroll);
    return m_input->handleWheel(event, WheelInputController::Action::VerticalScroll, Qt::Vertical);
}

void EditorWheelController::stop() {
    stopPanGlide();
    m_horizontalGestureActive = false;
    m_nativeZoomActive = false;
    m_pendingZoomFactor = 1.0;
    m_input->stop();
}

bool EditorWheelController::isHorizontalNavigationActive() const {
    if (m_input->isHorizontalAnimating() || m_horizontalGestureActive)
        return true;
    if (m_nativeZoomActive && m_zoomAxes.testFlag(Qt::Horizontal))
        return true;
    return m_panGliding && std::abs(m_panVelocity.x()) >= 0.5;
}

void EditorWheelController::cancelGesture() {
    m_touchpadGesture.cancelled();
    m_touchpadDevice = nullptr;
    stop();
}

void EditorWheelController::noteWheelInput(const QWheelEvent *event,
                                           const WheelInputController::Action resolvedAction) {
    // Anything that is not the touchpad stroke in progress cancels the pan
    // glide. The stroke itself has to keep the velocity its ScrollUpdate
    // events accumulate: clearing it on the way in makes ScrollEnd start a
    // glide at zero, and the first frame then stops immediately.
    if (event->deviceType() != QInputDevice::DeviceType::TouchPad) {
        stopPanGlide();
        m_horizontalGestureActive = false;
        return;
    }
    // Only a scroll stroke may pan: a zoom stream resolves to a zoom action,
    // and recording its pixelDelta would start a pan glide the moment the
    // zoom flick ends, scrolling the viewport the zoom never asked for.
    const bool panStroke = resolvedAction == WheelInputController::Action::HorizontalScroll ||
                           resolvedAction == WheelInputController::Action::VerticalScroll;
    const bool horizontalStroke =
        resolvedAction == WheelInputController::Action::HorizontalScroll ||
        resolvedAction == WheelInputController::Action::HorizontalZoom ||
        std::abs(event->pixelDelta().x()) >= 0.5;
    switch (event->phase()) {
        case Qt::ScrollBegin:
            stopPanGlide();
            m_horizontalGestureActive = horizontalStroke;
            m_systemMomentum = false;
            m_glideLastMs = now();
            break;
        case Qt::ScrollUpdate:
            // A glide still running here is a previous stroke (Begin was
            // skipped). Drop its speed. Otherwise keep the samples from this
            // stroke.
            stopPanGlide(m_panGliding);
            m_horizontalGestureActive = m_horizontalGestureActive || horizontalStroke;
            if (panStroke)
                trackPanVelocity(event);
            break;
        case Qt::ScrollMomentum:
            // The system is gliding. Forget our estimate so ScrollEnd does
            // not start a second one on top of those increments.
            stopPanGlide();
            m_horizontalGestureActive = m_horizontalGestureActive || horizontalStroke;
            m_systemMomentum = true;
            break;
        case Qt::ScrollEnd:
            if (panStroke && !m_systemMomentum)
                startPanGlide();
            m_horizontalGestureActive = false;
            m_systemMomentum = false;
            break;
        case Qt::NoScrollPhase:
            stopPanGlide();
            m_horizontalGestureActive = false;
            break;
    }
}

void EditorWheelController::trackPanVelocity(const QWheelEvent *event) {
    if (event->pixelDelta().isNull())
        return;
    const auto timestamp = now();
    const auto dt = static_cast<double>(timestamp - m_glideLastMs) / 1000.0;
    m_glideLastMs = timestamp;
    if (dt <= 0.0)
        return;
    const QPointF instant(event->pixelDelta().x() / dt, event->pixelDelta().y() / dt);
    m_panVelocity = m_panVelocity * velocitySmoothing + instant * (1.0 - velocitySmoothing);
}

void EditorWheelController::startPanGlide() {
    if (!m_touchTarget || !m_surface)
        return;
    // No separate start threshold: a speed already below the stop threshold
    // ends the glide on its first frame.
    m_panGliding = true;
    m_glideLastMs = now();
    m_glideTimer.setInterval(editorGlideIntervalMs(m_surface, glideIntervalMs));
    m_glideTimer.start();
}

void EditorWheelController::stopPanGlide(const bool forgetVelocity) {
    m_panGliding = false;
    if (forgetVelocity)
        m_panVelocity = {};
    m_glideTimer.stop();
}

void EditorWheelController::onGlideFrame() {
    if (!quickItemWindowVisible(m_surface)) {
        stopPanGlide();
        return;
    }
    const auto timestamp = now();
    const auto dt = static_cast<double>(timestamp - m_glideLastMs) / 1000.0;
    m_glideLastMs = timestamp;
    if (dt <= 0.0)
        return;

    m_touchTarget->panTouchViewportBy(m_panVelocity * dt);
    m_panVelocity *= std::exp(-glideDecayPerSecond * dt);
    if (std::hypot(m_panVelocity.x(), m_panVelocity.y()) < panGlideStopSpeed)
        stopPanGlide();
}

qint64 EditorWheelController::now() const {
    return m_clock.elapsed();
}
