#pragma once

#include "UI/Views/TrackEditor/TrackListView.h"
#include "QuickItems.h"
#include "PointerInput.h"
#include <QGuiApplication>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace TestSupport {
    inline QQuickItem *sidebarRow(TrackListView *host, int index) {
        return findQuickItem(host->rootObject(), [index](QQuickItem *item) {
            return item->objectName() == QStringLiteral("trackControlRow") &&
                   item->property("index").toInt() == index;
        });
    }

    inline QQuickItem *sidebarControl(TrackListView *host, int index, const QString &name) {
        return findQuickItem(sidebarRow(host, index),
                           [&name](QQuickItem *item) { return item->objectName() == name; });
    }

    inline void clickSidebarItem(TrackListView *host, QQuickItem *item, bool doubleClick = false) {
        QVERIFY(item);
        auto *window = item->window();
        QVERIFY(window && window == host->rootObject()->window());
        if (doubleClick) {
            QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, quickCenter(item));
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, quickCenter(item));
        } else
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, quickCenter(item));
    }

    inline QQuickItem *popupControl(const QString &name, const QString &text = {},
                                    bool submenu = false) {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            auto *popup = qobject_cast<QQuickWindow *>(window);
            if (!popup || !popup->isVisible() || !popup->isExposed() || popup->type() != Qt::Popup)
                continue;
            auto *found = findQuickItem(popup->contentItem(), [&](QQuickItem *item) {
                return item->isVisible() && (!submenu || item->property("subMenu").value<QObject *>()) &&
                       (name.isEmpty() || item->objectName() == name) &&
                       (text.isEmpty() || item->property("text").toString() == text);
            });
            if (found)
                return found;
        }
        return nullptr;
    }

    inline QQuickWindow *openedPopupWindow(QObject *menu) {
        if (!menu || !menu->property("opened").toBool())
            return nullptr;
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        auto *window = content ? content->window() : nullptr;
        return window && window->isExposed() && window->type() == Qt::Popup ? window : nullptr;
    }

    inline void clickPopupControl(QQuickItem *item) {
        QVERIFY(item && item->window());
        const QPointer<QQuickItem> entry(item);
        const QPointer<QQuickWindow> window(item->window());
        QTRY_VERIFY(entry && window && window->isExposed() &&
                    QRect(QPoint(), window->size()).contains(quickCenter(entry)));
        const auto position = window->mapToGlobal(quickCenter(entry));
        auto *owner = window->transientParent();
        // A windowed menu grabs input on its owner and forwards it to the row under the pointer.
        const QPointer<QWindow> receiver(owner && owner->geometry().contains(position)
                                            ? owner : window.data());
        const auto target = receiver->mapFromGlobal(position);
        QTest::mouseMove(receiver, target);
        QVERIFY(receiver && window && entry && entry->window() == window && window->isVisible());
        QTest::mouseClick(receiver, Qt::LeftButton, Qt::NoModifier, target);
    }

    inline void choosePopupSubmenuAction(const QString &title, const QString &text) {
        QQuickItem *branch = nullptr;
        QTRY_VERIFY2((branch = popupControl({}, title, true)), qPrintable(title));
        const QPointer<QObject> submenu = branch->property("subMenu").value<QObject *>();
        auto *window = branch->window();
        const auto point = quickCenter(branch);
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QVERIFY(QGuiApplication::screenAt(window->mapToGlobal(point)));
        QCursor::setPos(window->mapToGlobal(point));
        clickPopupControl(branch);

        QQuickWindow *submenuWindow = nullptr;
        QTRY_VERIFY2((submenuWindow = openedPopupWindow(submenu)), qPrintable(title));
        QQuickItem *action = nullptr;
        QTRY_VERIFY2((action = findQuickItem(submenuWindow->contentItem(), [&text](QQuickItem *item) {
                         return item->isVisible() && item->objectName() == QStringLiteral("quickMenuAction") &&
                                item->property("text").toString() == text;
                     })), qPrintable(text));
        const auto at = quickCenter(action);
        QVERIFY(QRect(QPoint(), submenuWindow->size()).contains(at));
        QVERIFY(QGuiApplication::screenAt(submenuWindow->mapToGlobal(at)));
        QCursor::setPos(submenuWindow->mapToGlobal(at));
        clickPopupControl(action);
    }
}
