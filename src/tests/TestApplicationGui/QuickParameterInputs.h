#pragma once

#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "../TestSupport/QuickItems.h"

#include <QQuickItem>
#include <QGuiApplication>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace ParameterInputs {
    inline QQuickItem *find(QQuickItem *item, const QString &name) {
        if (!item || item->objectName() == name)
            return item;
        for (auto *child : item->childItems()) {
            if (auto *result = find(child, name))
                return result;
        }
        return nullptr;
    }

    inline QQuickItem *find(QWidget &panel, const QString &name) {
        for (auto *host : panel.findChildren<QQuickWidget *>()) {
            if (auto *item = find(host->rootObject(), name))
                return item;
        }
        return nullptr;
    }

    inline QQuickItem *find(ParamEditorView &panel, const QString &name) {
        return find(panel.quickContent(), name);
    }

    inline QQuickWidget *hostFor(QWidget &panel, QQuickItem &item) {
        for (auto *host : panel.findChildren<QQuickWidget *>()) {
            if (host->quickWindow() == item.window())
                return host;
        }
        return nullptr;
    }

    inline QQuickWindow *hostFor(ParamEditorView &panel, QQuickItem &item) {
        return item.window() == panel.quickContent()->window() ? item.window() : nullptr;
    }

    inline void polishInputLayout(QQuickItem &item) {
        if (auto *parent = item.parentItem())
            polishInputLayout(*parent);
        item.ensurePolished();
    }

    inline void click(QWidget &panel, QQuickItem &item) {
        auto *host = hostFor(panel, item);
        QVERIFY(host);
        auto *owner = host->window();
        if (!owner->isActiveWindow())
            owner->activateWindow();
        QTRY_COMPARE(QGuiApplication::focusWindow(), owner->windowHandle());
        polishInputLayout(item);
        QVERIFY(item.isVisible() && !item.size().isEmpty() && host->isVisible());
        QTest::mouseClick(host, Qt::LeftButton, Qt::NoModifier,
                          item.mapToScene(item.boundingRect().center()).toPoint());
    }

    inline void click(ParamEditorView &panel, QQuickItem &item) {
        auto *host = hostFor(panel, item);
        QVERIFY(host);
        if (!host->isActive())
            host->requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), host);
        polishInputLayout(item);
        QVERIFY(item.isVisible() && !item.size().isEmpty() && host->isVisible());
        QTest::mouseClick(host, Qt::LeftButton, Qt::NoModifier,
                          item.mapToScene(item.boundingRect().center()).toPoint());
    }

    inline QImage grabItem(QQuickItem &item) {
        return TestSupport::grabQuickRect(*item.window(), item.mapRectToScene(item.boundingRect()));
    }

    enum class ChoiceInput { Keyboard, Pointer };

    template <class Panel>
    inline void choose(Panel &panel, QQuickItem &combo, const QString &name,
                       ChoiceInput input = ChoiceInput::Keyboard) {
        const int index = combo.property("model").toStringList().indexOf(name);
        QVERIFY(index >= 0);
        auto *popup = combo.property("popup").value<QObject *>();
        QVERIFY(popup);
        click(panel, combo);
        QTRY_VERIFY(popup->property("visible").toBool());
        if (input == ChoiceInput::Pointer) {
            auto *list = popup->property("contentItem").value<QQuickItem *>();
            QVERIFY(list && list->window());
            QQuickItem *option = nullptr;
            QMetaObject::invokeMethod(list, "forceLayout");
            QVERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, option),
                                             Q_ARG(int, index)) &&
                    option);
            const auto point = option->mapToScene(option->boundingRect().center()).toPoint();
            QVERIFY(QRect(QPoint(), list->window()->size()).contains(point));
            QTest::mouseClick(list->window(), Qt::LeftButton, Qt::NoModifier, point);
        } else {
            // The selector retains keyboard focus while its non-focusable list window is open.
            auto *host = hostFor(panel, combo);
            QVERIFY(host);
            QTRY_VERIFY(combo.hasActiveFocus());
            QTest::keyClick(host, Qt::Key_Home);
            for (int row = 0; row < index; ++row)
                QTest::keyClick(host, Qt::Key_Down);
            QTest::keyClick(host, Qt::Key_Return);
        }
        QCOMPARE(combo.property("currentIndex").toInt(), index);
        QCOMPARE(combo.property("currentText").toString(), name);
        QTRY_VERIFY(!popup->property("visible").toBool());
    }
}
