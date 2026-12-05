#pragma once

#include <QImage>
#include <QQuickItem>
#include <QQuickWindow>

namespace TestSupport {
    template <typename Predicate>
    QQuickItem *findQuickItem(QQuickItem *root, const Predicate &match) {
        if (!root)
            return nullptr;
        if (match(root))
            return root;
        for (auto *child : root->childItems())
            if (auto *found = findQuickItem(child, match))
                return found;
        return nullptr;
    }

    inline QPoint quickCenter(QQuickItem *item) {
        return item->mapToScene(item->boundingRect().center()).toPoint();
    }

    inline QImage grabQuickRect(QQuickWindow &surface, const QRectF &sceneRect) {
        const auto dpr = surface.effectiveDevicePixelRatio();
        const auto origin = (sceneRect.topLeft() * dpr).toPoint();
        const auto end = (sceneRect.bottomRight() * dpr).toPoint();
        return surface.grabWindow().copy(QRect(origin, QSize(end.x() - origin.x(), end.y() - origin.y())));
    }

    inline QImage grabQuickItem(QQuickWindow &surface, const QQuickItem &item) {
        return grabQuickRect(surface, item.mapRectToScene(item.boundingRect()));
    }
}
