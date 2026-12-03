#pragma once

#include "UI/Views/TrackEditor/TrackListView.h"
#include "QuickItems.h"
#include <QGuiApplication>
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
        if (doubleClick) {
            QTest::mouseDClick(host, Qt::LeftButton, Qt::NoModifier, quickCenter(item));
            QTest::mouseRelease(host, Qt::LeftButton, Qt::NoModifier, quickCenter(item));
        } else
            QTest::mouseClick(host, Qt::LeftButton, Qt::NoModifier, quickCenter(item));
    }

    inline QQuickItem *popupControl(const QString &name, const QString &text = {}) {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            auto *popup = qobject_cast<QQuickWindow *>(window);
            if (!popup || !popup->isVisible() || popup->type() != Qt::Popup)
                continue;
            auto *found = findQuickItem(popup->contentItem(), [&](QQuickItem *item) {
                return item->isVisible() && (name.isEmpty() || item->objectName() == name) &&
                       (text.isEmpty() || item->property("text").toString() == text);
            });
            if (found)
                return found;
        }
        return nullptr;
    }

    inline void clickPopupControl(QQuickItem *item) {
        QVERIFY(item && item->window());
        QTest::mouseClick(item->window(), Qt::LeftButton, Qt::NoModifier, quickCenter(item));
    }
}
