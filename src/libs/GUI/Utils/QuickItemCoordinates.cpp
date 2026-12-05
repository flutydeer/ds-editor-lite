#include "QuickItemCoordinates.h"

#include <QQuickItem>
#include <QQuickRenderControl>

QPointF quickRenderWindowOffset(const QQuickItem &item) {
    QPoint offset;
    if (auto *scene = item.window())
        QQuickRenderControl::renderWindowFor(scene, &offset);
    return offset;
}

QPointF quickItemWindowOrigin(const QQuickItem &item) {
    return item.mapToScene(QPointF()) + quickRenderWindowOffset(item);
}
