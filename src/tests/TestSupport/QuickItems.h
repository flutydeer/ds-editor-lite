#pragma once

#include "PointerInput.h"
#include <QContextMenuEvent>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QSignalSpy>
#include <QtTest/QTest>
#include <optional>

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

    // Flickable needs movement beyond the drag threshold before release. Deliver
    // separate frames so Quick cannot coalesce the swipe into one touch update.
    inline bool moveTouchAcrossFrames(QQuickWindow &window, QTest::QTouchEventSequence &touch,
                                      int id, QPoint from, QPoint to) {
        constexpr int steps = 5;
        QSignalSpy frames(&window, &QQuickWindow::afterAnimating);
        for (int step = 1; step <= steps; ++step) {
            const auto previous = frames.size();
            touch.move(id, from + (to - from) * step / steps).commit();
            if (frames.size() == previous) {
                window.update();
                if (frames.size() == previous && !frames.wait())
                    return false;
            }
        }
        return true;
    }

    inline void polishQuickLayout(QQuickItem &item) {
        if (auto *parent = item.parentItem())
            polishQuickLayout(*parent);
        item.ensurePolished();
    }

    inline QQuickWindow *openedPopupWindow(QObject *menu) {
        if (!menu || !menu->property("opened").toBool())
            return nullptr;
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        auto *window = content ? content->window() : nullptr;
        return window && content->isVisible() && window->isVisible() && window->isExposed()
                   ? window : nullptr;
    }

    inline void hoverPopupControl(QQuickItem *item) {
        QVERIFY(item && item->window());
        polishQuickLayout(*item);
        // A native move at the popup's opening position can undo a synthetic hover.
        auto *window = item->window();
        hoverWindowAtGlobal(*window, window->mapToGlobal(quickCenter(item)));
    }

    inline void clickPopupControl(QQuickItem *item) {
        QVERIFY(item && item->window());
        const QPointer<QQuickItem> entry(item);
        const QPointer<QQuickWindow> window(item->window());
        polishQuickLayout(*entry);
        QTRY_VERIFY(entry && window && window->isExposed() && !entry->size().isEmpty() &&
                    QRect(QPoint(), window->size()).contains(quickCenter(entry)));
        const auto position = window->mapToGlobal(quickCenter(entry));
        const auto target = window->mapFromGlobal(position);
        QTest::mouseMove(window.data(), target);
        QVERIFY(window && entry && entry->window() == window && window->isVisible());
        QTest::mouseClick(window.data(), Qt::LeftButton, Qt::NoModifier, target);
    }

    inline void clickTextEditAction(QQuickItem &editor, const QString &text,
                                    std::optional<QPoint> rightClick = std::nullopt) {
        auto *window = editor.window();
        QVERIFY(window);
        if (rightClick) {
            QTest::mouseClick(window, Qt::RightButton, {}, *rightClick);
        } else {
            const auto position = quickCenter(&editor);
            QContextMenuEvent event(QContextMenuEvent::Mouse, position, window->mapToGlobal(position));
            QCoreApplication::sendEvent(window, &event);
        }
        QObject *menu = nullptr;
        const auto name = editor.objectName() + QStringLiteral("EditMenu");
        QTRY_VERIFY((menu = editor.findChild<QObject *>(name)) &&
                    menu->property("opened").toBool());
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        if (rightClick && content->window() != window && window->screen()) {
            const auto global = window->mapToGlobal(*rightClick);
            if (window->screen()->availableGeometry().right() - global.x() > content->width() + 18)
                QVERIFY(qAbs(content->mapToGlobal({0, 0}).x() - global.x()) <= 12);
        }
        const auto action = [content, &text] {
            return findQuickItem(content, [&](QQuickItem *item) {
                return item->isVisible() && item->property("text").toString() == text;
            });
        };
        QQuickItem *item = nullptr;
        QTRY_VERIFY((item = action()) && item->isEnabled() && item->window());
        // Menus embedded in a small dialog scroll their rows; bring the
        // requested row into the clipped viewport before clicking it.
        for (auto *ancestor = item->parentItem(); ancestor; ancestor = ancestor->parentItem()) {
            if (!ancestor->property("contentY").isValid() ||
                ancestor->metaObject()->indexOfMethod("positionViewAtIndex(int,int)") < 0)
                continue;
            const int count = ancestor->property("count").toInt();
            for (int index = 0; index < count; ++index) {
                QQuickItem *delegate = nullptr;
                if (!QMetaObject::invokeMethod(ancestor, "itemAtIndex",
                                               Q_RETURN_ARG(QQuickItem *, delegate),
                                               Q_ARG(int, index)))
                    break;
                if (!delegate || (delegate != item && !delegate->isAncestorOf(item)))
                    continue;
                const auto visibleRect = delegate->mapRectToItem(
                    ancestor, delegate->boundingRect()).intersected(ancestor->boundingRect());
                if (visibleRect.height() + 1 < delegate->height()) {
                    QMetaObject::invokeMethod(ancestor, "positionViewAtIndex",
                                              Q_ARG(int, index), Q_ARG(int, 1));
                    QCoreApplication::processEvents();
                }
                break;
            }
            break;
        }
        QTest::mouseClick(item->window(), Qt::LeftButton, {}, quickCenter(item));
        QTRY_VERIFY(!menu->property("visible").toBool());
    }

    inline QImage grabQuickRect(QQuickWindow &surface, const QRectF &sceneRect) {
        const auto dpr = surface.effectiveDevicePixelRatio();
        const auto clipped = sceneRect.intersected(QRectF(0, 0, surface.width(), surface.height()));
        if (clipped.isEmpty())
            return {};
        const auto origin = (clipped.topLeft() * dpr).toPoint();
        const auto end = (clipped.bottomRight() * dpr).toPoint();
        return surface.grabWindow().copy(QRect(origin, QSize(end.x() - origin.x(), end.y() - origin.y())));
    }

    inline QImage grabQuickItem(QQuickWindow &surface, const QQuickItem &item) {
        return grabQuickRect(surface, item.mapRectToScene(item.boundingRect()));
    }
}
