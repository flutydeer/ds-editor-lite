#pragma once

#include <QCoreApplication>
#include <QPointingDevice>
#include <QTabletEvent>
#include <QWindow>

namespace TestSupport {
    inline bool sendTabletEvent(QWindow &window, const QPointingDevice &device, QEvent::Type type,
                                const QPoint &position, qreal pressure, Qt::MouseButton button,
                                Qt::MouseButtons buttons, quint64 timestamp = 0) {
        QTabletEvent event(type, &device, position, window.mapToGlobal(position), pressure, 0, 0, 0,
                           0, 0, Qt::NoModifier, button, buttons);
        if (timestamp)
            event.setTimestamp(timestamp);
        event.setAccepted(false);
        QCoreApplication::sendEvent(&window, &event);
        return event.isAccepted();
    }
}
