#pragma once

#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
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

    inline void revealSetting(AppOptionsDialog &panel, QQuickItem *control) {
        QVERIFY(control);
        QVERIFY(control->isVisible());
        for (auto *item = control; item; item = item->parentItem())
            item->ensurePolished();
        QVERIFY(QMetaObject::invokeMethod(panel.bodyItem(), "revealControl",
                                          Q_ARG(QQuickItem *, control)));
    }

    inline void clickSetting(AppOptionsDialog &panel, QQuickItem *control) {
        QVERIFY(control && control->isEnabled());
        if (QGuiApplication::focusWindow() != &panel) {
            panel.requestActivate();
            QTRY_VERIFY(QGuiApplication::focusWindow() == &panel);
        }
        revealSetting(panel, control);
        if (QTest::currentTestFailed())
            return;
        const auto position = control->mapToScene(control->boundingRect().center()).toPoint();
        QVERIFY2(QRect(QPoint{}, panel.size()).contains(position), qPrintable(control->objectName()));
        QTest::mouseClick(&panel, Qt::LeftButton, {}, position);
    }

    inline QVariant settingValueAt(QQuickItem *choice, int index) {
        QVariant value;
        QMetaObject::invokeMethod(choice, "settingValueAt", Q_RETURN_ARG(QVariant, value),
                                  Q_ARG(int, index));
        return value;
    }

    inline int settingIndex(QQuickItem *choice, const QVariant &value) {
        for (int row = 0; row < choice->property("count").toInt(); ++row) {
            if (settingValueAt(choice, row) == value)
                return row;
        }
        return -1;
    }

    inline void chooseSetting(AppOptionsDialog &panel, QQuickItem *control, int row) {
        QVERIFY(row >= 0);
        clickSetting(panel, control);
        if (QTest::currentTestFailed())
            return;
        QPointer<QObject> popup = control->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool() && panel.isActive() &&
                    control->hasActiveFocus());
        QTest::keyClick(&panel, Qt::Key_Home);
        for (int i = 0; i < row; ++i)
            QTest::keyClick(&panel, Qt::Key_Down);
        QTest::keyClick(&panel, Qt::Key_Return);
        QTRY_VERIFY(!popup || !popup->property("visible").toBool());
    }

    inline void typeSettingText(AppOptionsDialog &panel, const QString &text) {
        QInputMethodEvent edit;
        edit.setCommitString(text);
        QCoreApplication::sendEvent(&panel, &edit);
    }

    inline void enterSettingText(AppOptionsDialog &panel, QQuickItem *editor, const QString &text) {
        clickSetting(panel, editor);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(editor->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        typeSettingText(panel, text);
        QCOMPARE(editor->property("text").toString(), text);
        QTest::keyClick(&panel, Qt::Key_Return);
    }

    inline void openOptionsPage(AppOptionsDialog &panel, AppOptionsGlobal::Option option) {
        panel.resize(920, 720);
        panel.show();
        panel.requestActivate();
        QTRY_VERIFY(panel.isActive());
        const int index = static_cast<int>(option) - 1;
        auto *tab =
            settingsItem(panel.bodyItem(), QStringLiteral("optionsCategory%1").arg(index));
        QVERIFY(tab && tab->isVisible());
        QTest::mouseClick(&panel, Qt::LeftButton, {},
                          tab->mapToScene(tab->boundingRect().center()).toPoint());
        QCOMPARE(panel.currentPage(), index);
    }
}
