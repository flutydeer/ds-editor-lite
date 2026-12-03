#pragma once

#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/SegmentedTabBar.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/Common/EditorInputSurface.h"

#include <QQuickItem>
#include <QTest>

namespace TestSupport {
    inline QQuickItem *panelButton(BottomPanelView &panel, const char *name) {
        return panel.titleBar()->tabBar()->quickContent()->findChild<QQuickItem *>(QLatin1String(name));
    }

    inline void clickPanelButton(BottomPanelView &panel, const char *name) {
        auto *button = panelButton(panel, name);
        QVERIFY(button);
        EditorInputSurface surface(button);
        QTRY_VERIFY(surface.isVisible());
        QVERIFY(button->isEnabled());
        auto *window = surface.renderWindow();
        const auto center = window->mapFromGlobal(button->mapToGlobal(button->boundingRect().center())).toPoint();
        QVERIFY(QRect(QPoint(), window->size()).contains(center));
        QTest::mouseClick(window, Qt::LeftButton, {}, center);
        QCoreApplication::sendPostedEvents(panel.titleBar(), QEvent::MetaCall);
    }
}
