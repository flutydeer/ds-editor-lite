#pragma once

#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/SegmentedTabBar.h"
#include "UI/Views/Common/TabPanelTitleBar.h"

#include <QQuickItem>
#include <QTest>

namespace TestSupport {
    inline QQuickItem *panelButton(BottomPanelView &panel, const char *name) {
        return panel.titleBar()->tabBar()->quickContent()->findChild<QQuickItem *>(QLatin1String(name));
    }

    inline void clickPanelButton(BottomPanelView &panel, const char *name) {
        auto *surface = panel.titleBar()->tabBar();
        auto *button = panelButton(panel, name);
        QVERIFY(button);
        QTRY_VERIFY(surface->isVisible() && button->isVisible());
        QVERIFY(button->isEnabled());
        const auto center = button->mapToScene(button->boundingRect().center()).toPoint();
        QVERIFY(surface->rect().contains(center));
        QTest::mouseClick(surface, Qt::LeftButton, {}, center);
        QCoreApplication::sendPostedEvents(panel.titleBar(), QEvent::MetaCall);
    }
}
