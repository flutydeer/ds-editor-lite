#pragma once

#include "QuickItems.h"

#include <QGuiApplication>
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
        QPoint position;
        const auto ready = [&] {
            if (!window->isExposed() || !control->isVisible() || !control->isEnabled())
                return false;
            // A newly loaded rule form can have its implicit size before the outer panes lay it out.
            polishQuickLayout(*control);
            // Text inputs report the rendered text bounds separately from their hit area.
            const auto center = QPointF(control->width(), control->height()) / 2;
            position = control->mapToScene(center).toPoint();
            return !control->size().isEmpty() && QRect(QPoint(), window->size()).contains(position);
        };
        QTRY_VERIFY2(ready(), qPrintable(control->objectName()));
        QTest::mouseClick(window, Qt::LeftButton, {}, position);
    }

    inline void typeLyricRuleText(QQuickItem *field, const QString &text) {
        QVERIFY(field && field->window());
        auto *window = field->window();
        if (QGuiApplication::focusWindow() != window) {
            window->requestActivate();
            QTRY_COMPARE(QGuiApplication::focusWindow(), window);
        }
        clickLyricRuleControl(field);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY2(field->hasActiveFocus(), qPrintable(field->objectName()));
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
