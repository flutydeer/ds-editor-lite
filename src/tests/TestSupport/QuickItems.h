#pragma once

#include <QQuickItem>
#include <QQuickWidget>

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

    inline QQuickWidget *quickInputWidget(QQuickWidget *owner) {
        const auto *item = owner ? owner->rootObject() : nullptr;
        if (!item)
            return nullptr;
        for (QWidget *widget = owner; widget; widget = widget->parentWidget()) {
            auto *quick = qobject_cast<QQuickWidget *>(widget);
            if (quick && quick->quickWindow() == item->window())
                return quick;
        }
        return nullptr;
    }

    inline QImage grabQuickRect(QQuickWidget &surface, const QRectF &sceneRect) {
        const auto dpr = surface.devicePixelRatioF();
        const auto origin = (sceneRect.topLeft() * dpr).toPoint();
        const auto end = (sceneRect.bottomRight() * dpr).toPoint();
        return surface.grabFramebuffer().copy(QRect(origin, QSize(end.x() - origin.x(),
                                                               end.y() - origin.y())));
    }
}
