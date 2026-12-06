#include "FocusTapObserver.h"

#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QStyleHints>
#include <utility>

FocusTapObserver::FocusTapObserver(QQuickItem *parent) : QQuickItem(parent) {
    m_windowChanged = connect(this, &QQuickItem::windowChanged, this, &FocusTapObserver::watchWindow);
    watchWindow(window());
}

FocusTapObserver::~FocusTapObserver() {
    disconnect(m_windowChanged);
    watchWindow(nullptr);
}

void FocusTapObserver::watchWindow(QQuickWindow *window) {
    if (m_window)
        m_window->removeEventFilter(this);
    m_press = {};
    m_window = window;
    if (m_window)
        m_window->installEventFilter(this);
}

bool FocusTapObserver::observes(QPointF position) const {
    if (!isVisible() || !isEnabled() || !contains(mapFromScene(position)))
        return false;
    if (m_overlay && m_overlay->isVisible()) {
        const auto local = m_overlay->mapFromScene(position);
        if (m_overlay->childAt(local.x(), local.y()))
            return false;
    }
    return true;
}

void FocusTapObserver::beginTap(const QPointerEvent &event) {
    m_press = {};
    const auto *surface = parentItem();
    auto *focus = m_window->activeFocusItem();
    if (event.pointCount() != 1 || !focus || !surface || focus == surface ||
        !surface->isAncestorOf(focus))
        return;
    const auto &point = event.points().constFirst();
    if (observes(point.position()))
        m_press = {focus, event.pointingDevice(), point.position(), point.id()};
}

void FocusTapObserver::updateTap(const QPointerEvent &event, const bool released) {
    if (!m_press.focus || event.pointingDevice() != m_press.device)
        return;
    if (event.pointCount() != 1 || event.points().constFirst().id() != m_press.pointerId) {
        m_press = {};
        return;
    }
    const auto position = event.points().constFirst().position();
    if ((position - m_press.position).manhattanLength() >=
        QGuiApplication::styleHints()->startDragDistance()) {
        m_press = {};
        return;
    }
    if (!released)
        return;
    const auto previous = std::exchange(m_press, {}).focus;
    if (!observes(position))
        return;

    // The click's target can take focus on release. Check after normal delivery.
    QMetaObject::invokeMethod(this, [this, previous, position, window = m_window] {
        if (previous && window && m_window == window && window->isActive() &&
            window->activeFocusItem() == previous && observes(position))
            emit tapped(previous, position);
    }, Qt::QueuedConnection);
}

bool FocusTapObserver::eventFilter(QObject *watched, QEvent *event) {
    if (watched != m_window)
        return false;
    switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
            if (const auto *mouse = static_cast<QMouseEvent *>(event);
                mouse->buttons() == Qt::LeftButton)
                beginTap(*mouse);
            else
                m_press = {};
            break;
        case QEvent::TouchBegin:
            beginTap(*static_cast<QPointerEvent *>(event));
            break;
        case QEvent::MouseMove:
        case QEvent::TouchUpdate:
            updateTap(*static_cast<QPointerEvent *>(event), false);
            break;
        case QEvent::MouseButtonRelease:
            if (const auto *mouse = static_cast<QMouseEvent *>(event);
                mouse->button() == Qt::LeftButton)
                updateTap(*mouse, true);
            break;
        case QEvent::TouchEnd:
            updateTap(*static_cast<QPointerEvent *>(event), true);
            break;
        case QEvent::TouchCancel:
        case QEvent::WindowDeactivate:
        case QEvent::Hide:
            m_press = {};
            break;
        default:
            break;
    }
    return false;
}
