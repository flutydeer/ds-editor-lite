#pragma once

#include <QCoreApplication>
#include <QEnterEvent>
#include <QQuickWidget>
#include <QQuickWindow>

inline bool forwardQuickWidgetEnter(QQuickWidget &host, QEnterEvent &event) {
    // QWidget reports the outer window position as the scene position. The embedded
    // Quick scene starts at the widget's own top-left.
    QEnterEvent local(event.position(), event.position(), event.globalPosition(),
                      event.pointingDevice());
    local.setTimestamp(event.timestamp());
    const bool handled = QCoreApplication::sendEvent(host.quickWindow(), &local);
    event.setAccepted(local.isAccepted());
    return handled;
}
