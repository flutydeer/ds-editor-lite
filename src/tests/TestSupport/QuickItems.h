#pragma once

#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QQuickRenderControl>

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

    inline QQuickWindow *quickInputWindow(QWidget *, const QQuickItem *item) {
        return item ? item->window() : nullptr;
    }

    inline QQuickWindow *quickInputWindow(QQuickWidget *owner) {
        return owner && owner->rootObject() ? owner->rootObject()->window() : nullptr;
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

    inline QQuickWidget *quickInputWidget(QWidget *owner, const QQuickItem *item) {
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

    inline QQuickWidget *quickInputWidget(QQuickWidget *owner) {
        return quickInputWidget(owner, owner ? owner->rootObject() : nullptr);
    }

    inline QImage grabQuickItem(QQuickWidget &surface, const QQuickItem &item) {
        const auto api = surface.quickWindow()->rendererInterface()->graphicsApi();
        const auto image = api == QSGRendererInterface::Software ? surface.grab().toImage()
                                                                : surface.grabFramebuffer();
        const auto dpr = surface.devicePixelRatioF();
        const auto bounds = item.mapRectToScene(item.boundingRect());
        const QRect pixels((bounds.topLeft() * dpr).toPoint(), (bounds.size() * dpr).toSize());
        if (!image.rect().contains(pixels))
            return {};
        auto frame = image.copy(pixels);
        frame.setDevicePixelRatio(dpr);
        return frame;
    }
}
