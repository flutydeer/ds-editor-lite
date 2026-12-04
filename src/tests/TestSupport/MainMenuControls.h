#pragma once

#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Utils/QuickMenu.h"
#include "QuickItems.h"
#include "PointerInput.h"

#include <QAction>
#include <QPointer>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

namespace TestSupport {
    inline void resizeInlineMenu(MainMenuView &menu, int width) {
        auto *strip = menu.quickStrip();
        QVERIFY(strip && strip->parentItem());
        // Constrain the slot so the strip still receives its width from the layout.
        QVERIFY(QQmlProperty::write(strip->parentItem(), "width", width));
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

    inline void openMainMenu(MainMenuView &bar, QuickMenu &menu) {
        auto *strip = bar.quickStrip();
        QVERIFY(strip && strip->isVisible() && strip->window());
        const auto position = bar.actionGeometry(menu.menuAction()).center();
        if (QGuiApplication::platformName() != QStringLiteral("offscreen"))
            hoverWindowAtGlobal(*strip->window(), strip->mapToGlobal(position).toPoint());
        QTest::mouseClick(strip->window(), Qt::LeftButton, Qt::NoModifier,
                          strip->mapToScene(position).toPoint());
        QTRY_VERIFY(bar.menuSurface(&menu));
    }

    inline void clickMenuRow(MainMenuView &bar, QuickMenu &menu, QAction &action) {
        const QPointer<QQuickItem> surface(bar.menuSurface(&menu));
        QVERIFY(surface);
        QQuickItem *item = nullptr;
        QTRY_VERIFY(surface && (item = menuRow(*surface, &action)) && item->window() &&
                    item->isVisible() && item->isEnabled());
        const QPointer<QAction> guard(&action);
        const QSignalSpy invoked(&action, &QAction::triggered);
        auto *submenu = QuickMenu::fromAction(&action);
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
