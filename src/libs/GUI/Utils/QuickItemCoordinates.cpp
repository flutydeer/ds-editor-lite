#include "QuickItemCoordinates.h"

#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>

QWindow *quickRenderWindow(const QQuickItem *item) {
    auto *scene = item ? item->window() : nullptr;
    if (scene) {
        if (auto *window = QQuickRenderControl::renderWindowFor(scene))
            return window;
    }
    return scene;
}

bool quickItemWindowVisible(const QQuickItem *item) {
    const auto *window = quickRenderWindow(item);
    return window && window->isVisible() && item->isVisible();
}

QPointF quickRenderWindowOffset(const QQuickItem &item) {
    QPoint offset;
    if (auto *scene = item.window())
        QQuickRenderControl::renderWindowFor(scene, &offset);
    return offset;
}

QPointF quickItemWindowOrigin(const QQuickItem &item) {
    return item.mapToScene(QPointF()) + quickRenderWindowOffset(item);
}
