#include "tst_application_gui.h"
#include "Bootstrap/WindowPlacement.h"

#include <QGuiApplication>
#include <QScreen>
#include <QSignalSpy>
#include <QWindow>
#include <QtEndian>
#include <QtTest/QTest>

namespace {
    class PlacementWindow final : public QWindow {
    public:
        PlacementWindow() {
            // Compare client geometry without platform-specific frame offsets.
            setFlag(Qt::FramelessWindowHint);
            placement.restoreOrPlace({}, {400, 240});
            showNormal();
        }

        void minimizeAndRestore() {
            // windowState() reflects the request before an asynchronous platform has
            // finished minimizing. Wait for the window system to report both transitions.
            showMinimized();
            QTRY_COMPARE(reportedState, Qt::WindowMinimized);
            showNormal();
            QTRY_COMPARE(reportedState, Qt::WindowNoState);
            QCoreApplication::processEvents();
        }

    private:
        bool event(QEvent *event) override {
            if (event->type() == QEvent::WindowStateChange)
                reportedState = windowState();
            return QWindow::event(event);
        }

        WindowPlacement placement{*this};
        Qt::WindowState reportedState = Qt::WindowNoState;
    };
}

void ApplicationGuiTests::minimizingPreservesPartiallyVisibleWindowPlacement() {
    PlacementWindow window;
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCoreApplication::processEvents();

    const auto screen = window.screen()->availableGeometry();
    QSignalSpy moved(&window, &QWindow::xChanged);
    window.setPosition(screen.left() - window.width() / 3,
                       screen.center().y() - window.height() / 2);
    QTRY_VERIFY(!moved.isEmpty());
    QVERIFY(window.x() < screen.left() && screen.intersects(window.geometry()));
    const QRect before = window.geometry();
    window.minimizeAndRestore();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCOMPARE(window.geometry(), before);

    // Some window managers move the client back inside the work area while restoring.
    connect(&window, &QWindow::windowStateChanged, &window,
            [&window, screen, before](Qt::WindowState state) {
                if (state == Qt::WindowNoState)
                    window.setPosition(screen.left(), before.y());
            });
    window.minimizeAndRestore();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(window.geometry(), before);
}

void ApplicationGuiTests::restoringRecoversAWindowOutsideAllScreens() {
    PlacementWindow window;
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCoreApplication::processEvents();

    QRect desktop;
    for (const auto *screen : QGuiApplication::screens())
        desktop |= screen->geometry();
    window.setPosition(desktop.right() + 100, desktop.center().y());
    const auto before = window.geometry();
    window.minimizeAndRestore();
    if (QTest::currentTestFailed())
        return;
    const auto available = [&] {
        return window.screen() ? window.screen()->availableGeometry() : QRect{};
    };
    QTRY_VERIFY2(available().contains(window.geometry()),
                 qPrintable(QStringLiteral("Before %1, restored %2, available %3")
                                .arg(QDebug::toString(before), QDebug::toString(window.geometry()),
                                     QDebug::toString(available()))));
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
