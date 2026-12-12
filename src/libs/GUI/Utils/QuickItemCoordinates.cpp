#include "QuickItemCoordinates.h"

#include <QQuickItem>
#include <QQuickWindow>

QWindow *quickItemWindow(const QQuickItem *item) {
    return item ? item->window() : nullptr;
}

bool quickItemWindowVisible(const QQuickItem *item) {
    const auto *window = quickItemWindow(item);
    return window && window->isVisible() && item->isVisible();
}

QPointF quickItemWindowOrigin(const QQuickItem &item) {
    return item.mapToScene(QPointF());
}
