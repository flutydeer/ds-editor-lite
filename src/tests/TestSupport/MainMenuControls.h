#pragma once

#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "QuickItems.h"

#include <QAction>
#include <QMenu>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QResizeEvent>
#include <QSignalSpy>
#include <QTest>

namespace TestSupport {
    inline void resizeInlineMenu(MainMenuView &menu, int width) {
        const auto previous = menu.size();
        menu.setFixedWidth(width);
        if (!menu.isVisible() && menu.size() != previous) {
            // The controller stays hidden while the inline menu renders in the Quick scene.
            QResizeEvent resized(menu.size(), previous);
            QCoreApplication::sendEvent(&menu, &resized);
        }
    }

    inline QQuickItem *menuRow(QQuickItem &parent, const QAction *action) {
        for (auto *item : parent.childItems()) {
            if (item->property("modelAction").value<QObject *>() == action)
                return item;
            if (auto *row = menuRow(*item, action))
                return row;
        }
        return nullptr;
    }

    inline void openMainMenu(MainMenuView &bar, QMenu &menu) {
        auto *strip = bar.findChild<QQuickWidget *>(QStringLiteral("mainMenuStrip"));
        auto *input = quickInputWindow(strip);
        QVERIFY(input && strip->rootObject()->isVisible());
        const auto position = bar.actionGeometry(menu.menuAction()).center();
        QTest::mouseClick(input, Qt::LeftButton, Qt::NoModifier,
                          strip->rootObject()->mapToScene(position).toPoint());
        QTRY_VERIFY(bar.menuSurface(&menu));
    }

    inline void clickMenuRow(MainMenuView &bar, QMenu &menu, QAction &action) {
        const QPointer<QQuickItem> surface(bar.menuSurface(&menu));
        QVERIFY(surface);
        QQuickItem *item = nullptr;
        QTRY_VERIFY(surface && (item = menuRow(*surface, &action)) && item->window() &&
                    item->isVisible() && item->isEnabled());
        const QPointer<QAction> guard(&action);
        const QSignalSpy invoked(&action, &QAction::triggered);
        auto *submenu = action.menu();
        QTest::mouseClick(item->window(), Qt::LeftButton, Qt::NoModifier,
                          item->mapToScene(item->boundingRect().center()).toPoint());
        if (submenu)
            QTRY_VERIFY(bar.menuSurface(submenu));
        else {
            // A recent-project command can rebuild its menu and destroy itself during activation.
            QTRY_VERIFY(!guard || invoked.size() == 1);
            QTRY_VERIFY(!bar.menuSurface(&menu));
        }
    }
}
