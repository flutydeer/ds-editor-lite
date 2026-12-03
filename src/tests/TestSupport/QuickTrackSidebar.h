#pragma once

#include "UI/Views/TrackEditor/TrackListView.h"
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace TestSupport {
    template <typename Predicate>
    QQuickItem *sidebarItem(QQuickItem *root, const Predicate &match) {
        if (!root)
            return nullptr;
        if (match(root))
            return root;
        for (auto *child : root->childItems())
            if (auto *found = sidebarItem(child, match))
                return found;
        return nullptr;
    }

    inline QQuickItem *sidebarRow(TrackListView *host, int index) {
        return sidebarItem(host->rootObject(), [index](QQuickItem *item) {
            return item->objectName() == QStringLiteral("trackControlRow") &&
                   item->property("index").toInt() == index;
        });
    }

    inline QQuickItem *sidebarControl(TrackListView *host, int index, const QString &name) {
        return sidebarItem(sidebarRow(host, index),
                           [&name](QQuickItem *item) { return item->objectName() == name; });
    }

    inline QPoint quickCenter(QQuickItem *item) {
        return item->mapToScene(item->boundingRect().center()).toPoint();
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
            auto *found = sidebarItem(popup->contentItem(), [&](QQuickItem *item) {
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
