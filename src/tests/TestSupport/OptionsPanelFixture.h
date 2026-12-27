#pragma once

#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "QuickItems.h"
#include <QCursor>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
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
        polishQuickLayout(*control);
        QVERIFY(QMetaObject::invokeMethod(panel.bodyItem(), "revealControl",
                                          Q_ARG(QQuickItem *, control)));
    }

    inline QRectF visibleSettingBounds(const QQuickItem &control) {
        auto rect = control.mapRectToScene(control.boundingRect());
        for (auto *parent = control.parentItem(); parent; parent = parent->parentItem()) {
            if (parent->clip())
                rect = rect.intersected(parent->mapRectToScene(parent->boundingRect()));
        }
        return rect.intersected(QRectF(QPointF{}, control.window()->size()));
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
        const auto visible = visibleSettingBounds(*control);
        QVERIFY2(!visible.isEmpty(), qPrintable(control->objectName()));
        QTest::mouseClick(&panel, Qt::LeftButton, {}, visible.center().toPoint());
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
        const auto restoreCursor = qScopeGuard([pos = QCursor::pos()] { QCursor::setPos(pos); });
        clickSetting(panel, control);
        if (QTest::currentTestFailed())
            return;
        QPointer<QObject> popup = control->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool() && panel.isActive() &&
                    control->hasActiveFocus());
        // A native hover over the list can change the highlight between key events.
        // Keep the platform cursor on the field that opened it.
        hoverWindowAtGlobal(panel, panel.mapToGlobal(quickCenter(control)));
        if (QTest::currentTestFailed())
            return;
        QTest::keyClick(&panel, Qt::Key_Home);
        for (int i = 0; i < row; ++i)
            QTest::keyClick(&panel, Qt::Key_Down);
        QCOMPARE(control->property("highlightedIndex").toInt(), row);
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

    inline QQuickItem *currentSettingsContent(AppOptionsDialog &panel) {
        return settingsItem(panel.bodyItem(),
                            QStringLiteral("optionsContent%1").arg(panel.currentPage()));
    }

    inline void openOptionsPage(AppOptionsDialog &panel, AppOptionsGlobal::Option option) {
        panel.resize(920, 720);
        panel.show();
        panel.requestActivate();
        QTRY_VERIFY(panel.isActive() && panel.isExposed() && !panel.contentItem()->size().isEmpty());
        const int index = AppOptionsDialog::pageIndex(option);
        auto *tab =
            settingsItem(panel.bodyItem(), QStringLiteral("optionsCategory%1").arg(index));
        QVERIFY(tab && tab->isVisible());
        polishQuickLayout(*tab);
        const auto visible = visibleSettingBounds(*tab);
        QVERIFY(!visible.isEmpty());
        QTest::mouseClick(&panel, Qt::LeftButton, {}, visible.center().toPoint());
        QCOMPARE(panel.currentOption(), option);
    }
}
