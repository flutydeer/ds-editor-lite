#ifndef TESTSUPPORT_POINTERINPUT_H
#define TESTSUPPORT_POINTERINPUT_H

#include <QCoreApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPointer>
#include <QWindow>
#include <QtTest/QTest>

namespace TestSupport {
    inline void hoverWindowAtGlobal(QWindow &window, const QPoint &global) {
        const QPointer<QWindow> target(&window);
        QCursor::setPos(global);
        // Cocoa posts cursor moves through the system event queue.
        if (QGuiApplication::platformName() == QStringLiteral("cocoa") &&
            QGuiApplication::screenAt(global))
            QTRY_COMPARE(QCursor::pos(), global);
        QCoreApplication::processEvents();
        QVERIFY(target);
        // A QPA mouse move at the last global position is discarded even if the target changed.
        QMouseEvent move(QEvent::MouseMove, target->mapFromGlobal(global), global, Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &move);
        QCoreApplication::processEvents();
    }
}

#endif
