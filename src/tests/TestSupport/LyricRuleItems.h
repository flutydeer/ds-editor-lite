#pragma once

#include "QuickItems.h"

#include <QKeySequence>
#include <QtTest/QTest>

namespace TestSupport {
    inline QQuickItem *lyricRuleControl(QQuickItem *root, const QString &name) {
        return findQuickItem(root, [&name](auto *item) { return item->objectName() == name; });
    }

    inline QQuickItem *lyricRuleRow(QQuickItem *list, int index) {
        QQuickItem *row = nullptr;
        if (list)
            QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(row), index);
        return row;
    }

    inline void clickLyricRuleControl(QQuickItem *control) {
        QVERIFY(control && control->window());
        auto *window = control->window();
        const auto onScreen = [&] { return QRect(QPoint(), window->size()).contains(quickCenter(control)); };
        QTRY_VERIFY2(window->isExposed() && control->isVisible() && control->isEnabled() &&
                         !control->size().isEmpty() && onScreen(),
                     qPrintable(control->objectName()));
        QTest::mouseClick(window, Qt::LeftButton, {}, quickCenter(control));
    }

    inline void typeLyricRuleText(QQuickItem *field, const QString &text) {
        clickLyricRuleControl(field);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY2(field->hasActiveFocus(), qPrintable(field->objectName()));
        auto *window = field->window();
        QTest::keySequence(window, QKeySequence::SelectAll);
        for (const char key : text.toLatin1())
            QTest::keyClick(window, key);
        QTRY_COMPARE(field->property("text").toString(), text);
    }

    inline void selectLyricRuleTab(QQuickItem *root, const QString &title) {
        auto *tabs = lyricRuleControl(root, QStringLiteral("lyricTabs"));
        QVERIFY(tabs);
        auto *tab = findQuickItem(tabs, [&title](QQuickItem *item) {
            return item->property("checked").isValid() && item->property("text").toString() == title;
        });
        QVERIFY(tab);
        const auto selected = [tab] { return tab->property("checked").toBool(); };
        if (!selected())
            clickLyricRuleControl(tab);
        QTRY_VERIFY(selected());
    }
}
