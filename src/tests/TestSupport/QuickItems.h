#pragma once

#include <QContextMenuEvent>
#include <QImage>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/QTest>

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

    inline void clickTextEditAction(QQuickItem &editor, const QString &text) {
        auto *window = editor.window();
        QVERIFY(window);
        const auto position = quickCenter(&editor);
        QContextMenuEvent event(QContextMenuEvent::Mouse, position, window->mapToGlobal(position));
        QCoreApplication::sendEvent(window, &event);
        QObject *menu = nullptr;
        const auto name = editor.objectName() + QStringLiteral("EditMenu");
        QTRY_VERIFY((menu = editor.findChild<QObject *>(name)) &&
                    menu->property("opened").toBool());
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        const auto action = [content, &text] {
            return findQuickItem(content, [&](QQuickItem *item) {
                return item->isVisible() && item->property("text").toString() == text;
            });
        };
        QQuickItem *item = nullptr;
        QTRY_VERIFY((item = action()) && item->isEnabled() && item->window());
        QTest::mouseClick(item->window(), Qt::LeftButton, {}, quickCenter(item));
        QTRY_VERIFY(!menu->property("visible").toBool());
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
