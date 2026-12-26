#include "DirectScrollInput.h"
#include "UI/Views/Common/EditorTouchpadPointerSource.h"

#include <lite/GUI/Controls/WheelInputController.h>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QScopedValueRollback>
#include <QStyleHints>
#include <QWheelEvent>
#include <cmath>

DirectScrollInput::DirectScrollInput(QQuickItem *parent)
    : QQuickItem(parent), m_pan([this](QPointF movement, QPointF displacement) {
          {
              const QScopedValueRollback applying(m_applying, true);
              emit positionRequested(m_position + movement + displacement);
          }
          updateScrolling();
      }),
      m_glide([this](QPointF delta) { return applyPan(delta, Qt::ScrollMomentum); },
              [this](bool) { updateScrolling(); }) {
}

bool DirectScrollInput::scrolling() const {
    return m_wheelWindow || m_pointerPanning || m_pan.displaced() || m_glide.running();
}

void DirectScrollInput::updateScrolling() {
    const bool current = scrolling();
    if (current == m_scrolling)
        return;
    m_scrolling = current;
    emit scrollingChanged();
}

void DirectScrollInput::setScrollPosition(QPointF position) {
    if (m_position == position)
        return;
    m_position = position;
    // A keyboard command, scrollbar or a relayout can take over mid-rebound.
    if (!m_applying && (m_wheelWindow || m_pan.displaced() || m_glide.running()))
        reset();
    emit metricsChanged();
}

void DirectScrollInput::bind(QQuickItem *viewport, bool handleWheel) {
    if (!viewport)
        return;
    m_viewport = viewport;
    if (handleWheel)
        viewport->installEventFilter(this);
    EditorTouchpadPointerSource::addScrollArea(viewport);
}

void DirectScrollInput::panBy(QPointF delta, Qt::ScrollPhase phase) {
    m_glide.stop();
    m_pointerPanning = phase == Qt::ScrollBegin || phase == Qt::ScrollUpdate;
    applyPan(delta, phase);
    updateScrolling();
}

Qt::Orientations DirectScrollInput::applyPan(QPointF delta, Qt::ScrollPhase phase) {
    if (!m_viewport)
        return Qt::Horizontal | Qt::Vertical;
    emit panStarted();
    const auto stopped = m_pan.pan(m_position, -delta, m_maximum, m_viewport->size(), phase);
    updateScrolling();
    return stopped;
}

void DirectScrollInput::reset() {
    releaseWheel();
    m_glide.stop();
    m_pointerPanning = false;
    const bool displaced = m_pan.displaced();
    m_pan.reset();
    if (displaced)
        emit positionRequested(m_position);
    updateScrolling();
}

void DirectScrollInput::releaseWheel() {
    if (m_wheelWindow)
        m_wheelWindow->removeEventFilter(this);
    m_wheelWindow.clear();
    m_wheelDevice.clear();
}

bool DirectScrollInput::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() != QEvent::Wheel || !m_viewport || !m_viewport->isVisible() ||
        !m_viewport->isEnabled())
        return false;
    const auto *wheel = static_cast<QWheelEvent *>(event);
    const auto phase = wheel->phase();
    const bool panning =
        WheelInput::isDirectScroll(wheel) &&
        (wheel->modifiers() == Qt::NoModifier || wheel->modifiers() == Qt::ShiftModifier);
    if (watched == m_wheelWindow &&
        (!panning || phase == Qt::ScrollBegin || phase == Qt::NoScrollPhase ||
         m_wheelDevice != wheel->pointingDevice())) {
        // A new stroke must go through normal hit testing.
        reset();
        return false;
    }
    if (!panning || m_maximum.isNull()) {
        reset();
        return false;
    }
    if (phase == Qt::ScrollEnd && !m_wheelWindow)
        return false;
    QPointF delta = WheelInput::usesPixelDelta(wheel)
                        ? QPointF(wheel->pixelDelta())
                        : QPointF(wheel->angleDelta()) *
                              (QGuiApplication::styleHints()->wheelScrollLines() * 24.0 / 120.0);
    if (m_horizontalOnly)
        delta = {std::abs(delta.x()) > std::abs(delta.y()) ? delta.x() : delta.y(), 0};
    else if (wheel->modifiers() == Qt::ShiftModifier && !delta.x())
        delta = {delta.y(), 0};
    // A zero-delta begin cannot decide which nested viewport owns the stroke.
    // Let the first movement choose, then keep its end on the same viewport.
    if (!m_wheelWindow && delta.isNull()) {
        reset();
        event->accept();
        return true;
    }
    if (!m_wheelWindow) {
        const bool horizontal = std::abs(delta.x()) > std::abs(delta.y());
        if (!(horizontal ? m_maximum.x() : m_maximum.y()))
            return false;
        if (phase != Qt::NoScrollPhase && m_viewport->window()) {
            m_wheelDevice = wheel->pointingDevice();
            m_wheelWindow = m_viewport->window();
            m_wheelWindow->installEventFilter(this);
        }
    }
    if (phase == Qt::ScrollEnd)
        releaseWheel();
    const auto blocked = applyPan(delta, phase);
    m_glide.trackScroll(m_viewport, delta, *wheel, blocked);
    event->accept();
    return true;
}
