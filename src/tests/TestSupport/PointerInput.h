#ifndef TESTSUPPORT_POINTERINPUT_H
#define TESTSUPPORT_POINTERINPUT_H

#include <QCursor>
#include <QWindow>
#include <QtTest/QTest>

namespace TestSupport {
    inline void hoverWindowAtGlobal(QWindow &window, const QPoint &global) {
        // Cursor warping alone does not always produce a platform mouse move.
        QCursor::setPos(global);
        QCoreApplication::processEvents();
        QTest::mouseMove(&window, window.mapFromGlobal(global));
    }
}

#endif
