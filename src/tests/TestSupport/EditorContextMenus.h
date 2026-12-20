#pragma once

#include "QuickItems.h"
#include <QAction>
#include <QGuiApplication>
#include <QtTest/QTest>

namespace TestSupport {
    inline QQuickItem *editorContextMenu() {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            auto *surface = qobject_cast<QQuickWindow *>(window);
            if (!surface || !surface->isVisible() || !surface->isExposed())
                continue;
            if (auto *menu = findQuickItem(surface->contentItem(), [](QQuickItem *item) {
                    return item->isVisible() &&
                           item->objectName() == QStringLiteral("editorContextMenuContent");
                })) {
                return menu;
            }
        }
        return nullptr;
    }

    inline QQuickItem *editorContextAction(QQuickItem &menu, const QString &text) {
        return findQuickItem(&menu, [&text](QQuickItem *item) {
            return item->objectName() == QStringLiteral("applicationMenuAction") &&
                   item->isVisible() && item->property("text").toString() == text;
        });
    }

    inline QWindow *editorContextOwner(QQuickItem &menu) {
        return menu.window();
    }

    inline void clickEditorContextAction(QQuickItem *action) {
        QVERIFY(action && action->isEnabled());
        clickPopupControl(action);
    }

    inline void dismissEditorContextMenu() {
        if (auto *menu = editorContextMenu())
            QTest::keyClick(menu->window(), Qt::Key_Escape);
    }
}
