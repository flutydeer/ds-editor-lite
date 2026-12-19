#include "tst_application_gui.h"
#include "Bootstrap/WindowPlacement.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWindow>
#include <QtEndian>
#include <QtTest/QTest>

void ApplicationGuiTests::minimizingPreservesPartiallyVisibleWindowPlacement() {
    QWindow window;
    // Compare client geometry without platform-specific frame offsets.
    window.setFlag(Qt::FramelessWindowHint);
    WindowPlacement placement(window);
    placement.restoreOrPlace({}, {400, 240});
    window.showNormal();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCoreApplication::processEvents();

    const auto screen = window.screen()->availableGeometry();
    window.setPosition(screen.left() - window.width() / 3, screen.center().y() - window.height() / 2);
    QTRY_VERIFY(window.x() < screen.left() && screen.intersects(window.geometry()));
    const QRect before = window.geometry();
    window.showMinimized();
    QTRY_COMPARE(window.windowState(), Qt::WindowMinimized);
    window.showNormal();
    QTRY_COMPARE(window.windowState(), Qt::WindowNoState);
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    // Include deferred geometry corrections in the observed result.
    QCoreApplication::processEvents();
    QCOMPARE(window.geometry(), before);
}

void ApplicationGuiTests::restoringRecoversAWindowOutsideAllScreens() {
    QWindow window;
    window.setFlag(Qt::FramelessWindowHint);
    WindowPlacement placement(window);
    placement.restoreOrPlace({}, {400, 240});
    window.showNormal();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCoreApplication::processEvents();

    QRect desktop;
    for (const auto *screen : QGuiApplication::screens())
        desktop |= screen->geometry();
    window.setPosition(desktop.right() + 100, desktop.center().y());
    window.showMinimized();
    QTRY_COMPARE(window.windowState(), Qt::WindowMinimized);
    window.showNormal();
    QTRY_COMPARE(window.windowState(), Qt::WindowNoState);
    QTRY_VERIFY(window.screen() && window.screen()->availableGeometry().contains(window.geometry()));
}

void ApplicationGuiTests::savedWindowPlacementFitsTheCurrentScreen() {
    auto *screen = QGuiApplication::primaryScreen();
    QVERIFY(screen);
    const auto available = screen->availableGeometry();
    // Existing preferences contain Qt 6.6.3 geometry records for a 1100 x 400 client.
    const auto normal = QByteArray::fromHex(
        "01d9d0cb000300000000002a0000003600000479000001c90000002c00000038"
        "00000477000001c7000000000000000003200000002c0000003800000477000001c7");
    const auto maximized = QByteArray::fromHex(
        "01d9d0cb0003000000000000000000000000031f0000031f0000002c00000038"
        "00000477000001c70000000002000000032000000002000000020000031d0000031d");
    const auto screenWidth = screen->geometry().width();
    const auto forScreenWidth = [](QByteArray record, int width) {
        // The big-endian display width follows the screen index and two state bytes.
        constexpr qsizetype savedScreenWidthOffset = 46;
        qToBigEndian(qint32(width), record.data() + savedScreenWidthOffset);
        return record;
    };
    const struct {
        QByteArray geometry;
        Qt::WindowState state;
        bool restoresSize;
    } records[] = {
        {forScreenWidth(normal, screenWidth), Qt::WindowNoState, true},
        {forScreenWidth(maximized, screenWidth), Qt::WindowMaximized, true},
        {forScreenWidth(maximized, screenWidth / 2), Qt::WindowNoState, false},
    };

    for (const auto &record : records) {
        QWindow window;
        WindowPlacement placement(window);
        placement.restoreOrPlace(record.geometry, QSize(600, 300));
        window.setVisible(true);
        QCOMPARE(window.windowState(), record.state);
        if (record.state == Qt::WindowMaximized)
            window.showNormal();
        if (record.restoresSize) {
            QTRY_COMPARE(window.width(), available.width() <= 1100 ? available.width() - 2 : 1100);
            if (available.height() > 480)
                QTRY_COMPARE(window.height(), 400);
            QTRY_VERIFY2(available.contains(window.geometry()),
                         qPrintable(QDebug::toString(window.geometry())));
        } else {
            QTRY_COMPARE(window.size(), QSize(600, 300).boundedTo(available.size()));
        }
    }

    QWindow atScreenSize;
    atScreenSize.setScreen(screen);
    atScreenSize.setGeometry(available);
    QWindow reopened;
    WindowPlacement restored(reopened);
    restored.restoreOrPlace(WindowPlacement(atScreenSize).saveGeometry());
    QVERIFY(reopened.width() < available.width());
    QVERIFY(reopened.height() < available.height());
    QVERIFY(reopened.y() > available.top());
    QVERIFY(available.contains(reopened.geometry()));
}
