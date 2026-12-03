#pragma once

#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QApplication>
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

    inline void clickSetting(AppOptionsDialog &panel, QQuickItem *control) {
        QVERIFY(control);
        QTRY_VERIFY(control->isVisible() && control->isEnabled());
        QMetaObject::invokeMethod(panel.rootObject(), "revealControl",
                                  Q_ARG(QQuickItem *, control));
        auto *owner = panel.window();
        owner->activateWindow();
        QTRY_COMPARE(QGuiApplication::focusWindow(), owner->windowHandle());
        QTRY_VERIFY(!panel.grabFramebuffer().isNull());
        QTest::mouseClick(&panel, Qt::LeftButton, {},
                          control->mapToScene(control->boundingRect().center()).toPoint());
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
        QPointer<QObject> popup = control->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        auto *content = popup->property("contentItem").value<QQuickItem *>();
        QVERIFY(content && content->window());
        QTRY_VERIFY(panel.window()->isActiveWindow() && control->hasActiveFocus());
        QTest::keyClick(&panel, Qt::Key_Home);
        for (int i = 0; i < row; ++i)
            QTest::keyClick(&panel, Qt::Key_Down);
        QTest::keyClick(&panel, Qt::Key_Return);
        QTRY_VERIFY(!popup || !popup->property("visible").toBool());
    }

    inline void enterSettingText(AppOptionsDialog &panel, QQuickItem *editor, const QString &text) {
        clickSetting(panel, editor);
        QTRY_VERIFY(editor->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        QInputMethodEvent edit;
        edit.setCommitString(text);
        QCoreApplication::sendEvent(&panel, &edit);
        QCOMPARE(editor->property("text").toString(), text);
        QTest::keyClick(&panel, Qt::Key_Return);
    }

    inline void openOptionsPage(AppOptionsDialog &panel, AppOptionsGlobal::Option option) {
        ThemeManager::instance()->addStyleRoot(&panel);
        panel.resize(920, 720);
        panel.show();
        panel.activateWindow();
        QTRY_VERIFY(panel.isActiveWindow());
        const int index = static_cast<int>(option) - 1;
        auto *tab =
            settingsItem(panel.rootObject(), QStringLiteral("optionsCategory%1").arg(index));
        QVERIFY(tab && tab->isVisible());
        QTest::mouseClick(&panel, Qt::LeftButton, {},
                          tab->mapToScene(tab->boundingRect().center()).toPoint());
        QTRY_COMPARE(panel.currentPage(), index);
    }
}
