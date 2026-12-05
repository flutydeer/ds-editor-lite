#pragma once

#include <QGuiApplication>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace TestSupport {
    inline void showQuickEditorWindow(QQuickWindow &window, QSize size) {
        window.resize(size);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    }
}
