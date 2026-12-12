#pragma once

#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "QuickItems.h"

#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <QAccessible>
#include <QDebug>
#include <QQuickItem>
#include <QTest>

namespace TestSupport {
    inline QQuickItem *panelTab(TabPanelTitleBar &tabs, const QString &name) {
        return findQuickItem(tabs.quickContent(), [&name](QQuickItem *item) {
            const auto *control = QAccessible::queryAccessibleInterface(item);
            return control && control->role() == QAccessible::PageTab &&
                   control->text(QAccessible::Name) == name;
        });
    }

    inline QQuickItem *panelButton(BottomPanelView &panel, const char *name) {
        return panel.titleBar()->quickContent()->findChild<QQuickItem *>(QLatin1String(name));
    }

    inline void clickPanelButton(BottomPanelView &panel, const char *name) {
        auto *button = panelButton(panel, name);
        QVERIFY(button);
        QTRY_VERIFY(quickItemWindowVisible(button));
        QVERIFY(button->isEnabled());
        auto *window = button->window();
        const auto center = quickCenter(button);
        QVERIFY2(QRect(QPoint(), window->size()).contains(center),
                 qPrintable(QStringLiteral("Panel button %1 at %2 lies outside the %3 window")
                                .arg(QString::fromLatin1(name), QDebug::toString(center),
                                     QDebug::toString(window->size()))));
        QTest::mouseClick(window, Qt::LeftButton, {}, center);
        QCoreApplication::sendPostedEvents(panel.titleBar(), QEvent::MetaCall);
    }
}
