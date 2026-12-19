#include "tst_application_gui.h"
#include "Bootstrap/WindowPlacement.h"

#include <QGuiApplication>
#include <QDebug>
#include <QScreen>
#include <QSignalSpy>
#include <QWindow>
#include <QtEndian>
#include <QtTest/QTest>
#include <optional>
#include <QScopeGuard>
#include <qpa/qplatformscreen.h>
#include <qpa/qwindowsysteminterface.h>

namespace {
    class PlacementWindow final : public QWindow {
    public:
        PlacementWindow() {
            // Compare client geometry without platform-specific frame offsets.
            setFlag(Qt::FramelessWindowHint);
            placement.restoreOrPlace({}, {400, 240});
            showNormal();
            connect(screen(), &QScreen::availableGeometryChanged, this,
                    [this](const QRect &area) { QDebug(&transitions) << "work area" << area; });
        }

        void waitForFrame() {
            QVERIFY(QTest::qWaitForWindowExposed(this));
            updated = false;
            requestUpdate();
            QTRY_VERIFY(updated);
        }

        void placeAcrossLeftEdge() {
            waitForFrame();
            if (QTest::currentTestFailed())
                return;
            const auto area = screen()->availableGeometry();
            QSignalSpy moved(this, &QWindow::xChanged);
            setPosition(area.left() - width() / 3, area.center().y() - height() / 2);
            QTRY_VERIFY(!moved.isEmpty());
            QVERIFY(x() < area.left() && area.intersects(geometry()));
        }

        void minimize() {
            // windowState() reflects the request before an asynchronous platform has
            // finished minimizing. Wait for the window system to report both transitions.
            showMinimized();
            QTRY_COMPARE(reportedState, Qt::WindowMinimized);
        }

        void restore(std::optional<QPoint> latePosition = {}) {
            moveOnUpdate = latePosition;
            showNormal();
            QTRY_COMPARE(reportedState, Qt::WindowNoState);
        }

        void verifyRestored(const QRect &before, std::optional<QPoint> latePosition = {}) {
            minimize();
            if (QTest::currentTestFailed())
                return;
            restore(latePosition);
            if (QTest::currentTestFailed())
                return;
            // A platform can expose the window before deferred positioning has run.
            waitForFrame();
            if (QTest::currentTestFailed())
                return;
            QVERIFY(!moveOnUpdate);
            QTRY_VERIFY2(geometry() == before,
                         qPrintable(QStringLiteral("Expected %1, got %2. %3")
                                        .arg(QDebug::toString(before), QDebug::toString(geometry()),
                                             transitions)));
        }

    private:
        bool event(QEvent *event) override {
            if (event->type() == QEvent::UpdateRequest) {
                updated = true;
                if (reportedState == Qt::WindowNoState && moveOnUpdate) {
                    const auto position = *moveOnUpdate;
                    moveOnUpdate.reset();
                    setPosition(position);
                }
            }
            if (event->type() == QEvent::WindowStateChange)
                reportedState = windowState();
            if (event->type() == QEvent::WindowStateChange || event->type() == QEvent::Move ||
                event->type() == QEvent::Expose || event->type() == QEvent::UpdateRequest) {
                QDebug(&transitions) << event->type() << windowStates() << geometry();
            }
            return QWindow::event(event);
        }

        WindowPlacement placement{*this};
        Qt::WindowState reportedState = Qt::WindowNoState;
        QString transitions;
        std::optional<QPoint> moveOnUpdate;
        bool updated = false;
    };
}

void ApplicationGuiTests::minimizingPreservesPartiallyVisibleWindowPlacement() {
    PlacementWindow window;
    window.placeAcrossLeftEdge();
    if (QTest::currentTestFailed())
        return;

    const auto screen = window.screen()->availableGeometry();
    const QRect before = window.geometry();
    window.verifyRestored(before);
    if (QTest::currentTestFailed())
        return;

    // Some window managers move the client back inside the work area while restoring.
    const auto adjusted = connect(&window, &QWindow::windowStateChanged, &window,
                                  [&window, screen, before](Qt::WindowState state) {
                                      if (state == Qt::WindowNoState)
                                          window.setPosition(screen.left(), before.y());
                                  });
    window.verifyRestored(before);
    if (QTest::currentTestFailed())
        return;
    disconnect(adjusted);

    // The final native move can arrive after the normal state, as drawing resumes.
    window.verifyRestored(before, QPoint(screen.left(), before.y()));
}

void ApplicationGuiTests::restoringDistinguishesTemporaryWorkAreaChanges() {
    PlacementWindow window;
    window.placeAcrossLeftEdge();
    if (QTest::currentTestFailed())
        return;
    auto *screen = window.screen();
    const auto area = screen->availableGeometry();
    const auto nativeArea = screen->handle()->availableGeometry();
    const auto reportArea = [screen](const QRect &available) {
        QWindowSystemInterface::handleScreenGeometryChange(screen, screen->handle()->geometry(),
                                                           available);
        QWindowSystemInterface::flushWindowSystemEvents();
    };
    const auto cleanup = qScopeGuard([&] { reportArea(screen->handle()->availableGeometry()); });

    const auto before = window.geometry();
    window.minimize();
    if (QTest::currentTestFailed())
        return;

    // A dock can change its size for the minimized window, then return to its old size.
    const auto reduced = nativeArea.adjusted(0, 0, 0, -48);
    reportArea(reduced);
    QTRY_VERIFY(screen->availableGeometry().height() < area.height());
    reportArea(nativeArea);
    QTRY_COMPARE(screen->availableGeometry(), area);
    window.restore();
    if (QTest::currentTestFailed())
        return;
    window.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(window.geometry(), before);

    // A lasting work area change must still fit the window to the new bounds.
    reportArea(reduced);
    QTRY_VERIFY(screen->availableGeometry().height() < area.height());
    QTRY_VERIFY(screen->availableGeometry().contains(window.geometry()));
}

void ApplicationGuiTests::restoringRecoversAWindowOutsideAllScreens() {
    PlacementWindow window;
    window.waitForFrame();
    if (QTest::currentTestFailed())
        return;

    QRect desktop;
    for (const auto *screen : QGuiApplication::screens())
        desktop |= screen->geometry();
    window.setPosition(desktop.right() + 100, desktop.center().y());
    const auto before = window.geometry();
    window.minimize();
    if (QTest::currentTestFailed())
        return;
    window.restore();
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
    const auto normal =
        QByteArray::fromHex("01d9d0cb000300000000002a0000003600000479000001c90000002c00000038"
                            "00000477000001c7000000000000000003200000002c0000003800000477000001c7");
    const auto maximized =
        QByteArray::fromHex("01d9d0cb0003000000000000000000000000031f0000031f0000002c00000038"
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
        {forScreenWidth(normal,    screenWidth),     Qt::WindowNoState,   true },
        {forScreenWidth(maximized, screenWidth),     Qt::WindowMaximized, true },
        {forScreenWidth(maximized, screenWidth / 2), Qt::WindowNoState,   false},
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
