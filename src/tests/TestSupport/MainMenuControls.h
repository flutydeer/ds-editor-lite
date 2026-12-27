#pragma once

#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Utils/QuickMenu.h"
#include "QuickItems.h"
#include "PointerInput.h"

#include <QAction>
#include <QDebug>
#include <QPointer>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

namespace TestSupport {
    inline QAction *findMainMenuCommand(const MainMenuView &menu, const QString &label) {
        for (auto *entry : menu.topLevelMenuActions()) {
            if (auto *submenu = QuickMenu::fromAction(entry)) {
                for (auto *action : submenu->actions()) {
                    if (action->text().remove(u'&').startsWith(label))
                        return action;
                }
            }
        }
        return nullptr;
    }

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
        hoverWindowAtGlobal(*strip->window(), strip->mapToGlobal(position).toPoint());
        QTest::mouseClick(strip->window(), Qt::LeftButton, Qt::NoModifier,
                          strip->mapToScene(position).toPoint());
        QTRY_VERIFY(bar.menuSurface(&menu));
    }

    inline void clickMenuRow(MainMenuView &bar, QuickMenu &menu, QAction &action) {
        const QPointer<QQuickItem> surface(bar.menuSurface(&menu));
        QVERIFY(surface);
        QPointer<QQuickItem> item;
        const QPointer<QAction> guard(&action);
        const auto label = action.text();
        const auto rowIsClickable = [&] {
            item = surface && guard ? menuRow(*surface, guard) : nullptr;
            const auto *window = item ? item->window() : nullptr;
            if (!window || !window->isExposed() || !item->isVisible() || !item->isEnabled())
                return false;
            const auto center = item->boundingRect().center();
            return surface->contains(item->mapToItem(surface, center)) &&
                   QRect(QPoint(), window->size()).contains(quickCenter(item));
        };
        QTRY_VERIFY2(rowIsClickable(), qPrintable(label));
        const QSignalSpy invoked(&action, &QAction::triggered);
        auto *submenu = QuickMenu::fromAction(&action);
        const QPointer<QQuickWindow> popup(item->window());
        // Native popup exposure can change while the platform delivers the hover.
        hoverPopupControl(item);
        if (QTest::currentTestFailed() || (submenu && bar.menuSurface(submenu)))
            return;
        QTRY_VERIFY2(rowIsClickable() && item->window() == popup, qPrintable(label));
        const auto clickAt = quickCenter(item);
        const auto popupGeometry = popup->geometry();
        QTest::mouseClick(popup, Qt::LeftButton, Qt::NoModifier, clickAt);
        if (submenu) {
            QTRY_VERIFY2(bar.menuSurface(submenu),
                         qPrintable(QStringLiteral("%1 clicked at %2 in %3, parent open %4")
                                        .arg(label, QDebug::toString(clickAt),
                                             QDebug::toString(popupGeometry))
                                        .arg(bool(bar.menuSurface(&menu)))));
        } else {
            // A recent-project command can rebuild its menu and destroy itself during activation.
            QTRY_VERIFY2(!guard || invoked.size() == 1, qPrintable(label));
            QTRY_VERIFY(!bar.menuSurface(&menu));
        }
    }
}
