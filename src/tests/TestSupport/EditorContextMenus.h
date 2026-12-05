#pragma once

#include "QuickItems.h"
#include <QAction>
#include <QGuiApplication>
#include <QtTest/QTest>

namespace TestSupport {
    inline QQuickItem *editorContextMenu(const QWindow *excluding = nullptr) {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            auto *popup = qobject_cast<QQuickWindow *>(window);
            if (!popup || popup == excluding || popup->type() != Qt::Popup || !popup->isVisible())
                continue;
            if (auto *menu = findQuickItem(popup->contentItem(), [](QQuickItem *item) {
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
        return menu.window()->transientParent();
    }

    inline void clickEditorContextAction(QQuickItem *action) {
        QVERIFY(action && action->isEnabled() && action->window());
        QTest::mouseClick(action->window(), Qt::LeftButton, Qt::NoModifier, quickCenter(action));
    }

    inline void dismissEditorContextMenu() {
        if (auto *menu = editorContextMenu())
            QTest::keyClick(menu->window(), Qt::Key_Escape);
    }
}
