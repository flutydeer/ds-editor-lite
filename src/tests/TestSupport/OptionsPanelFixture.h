#pragma once

#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QQuickItem>
#include <QtTest/QTest>

namespace TestSupport {
    inline QQuickItem *settingsItem(QQuickItem *parent, const QString &name) {
        if (!parent || parent->objectName() == name)
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = settingsItem(child, name))
                return match;
        }
        return nullptr;
    }

    inline void openOptionsPage(AppOptionsDialog &panel, AppOptionsGlobal::Option option) {
        ThemeManager::instance()->addStyleRoot(&panel);
        panel.resize(920, 720);
        panel.show();
        panel.activateWindow();
        QTRY_VERIFY(panel.isActiveWindow());
        const int index = static_cast<int>(option) - 1;
        auto *tab = settingsItem(panel.rootObject(), QStringLiteral("optionsCategory%1").arg(index));
        QVERIFY(tab && tab->isVisible());
        QTest::mouseClick(&panel, Qt::LeftButton, {}, tab->mapToScene(tab->boundingRect().center()).toPoint());
        QTRY_COMPARE(panel.currentPage(), index);
    }
}
