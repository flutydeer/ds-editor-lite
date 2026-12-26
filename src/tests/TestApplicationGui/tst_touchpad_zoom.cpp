#include "tst_application_gui.h"
#include "../TestSupport/QuickPianoCoordinates.h"

#include <QCoreApplication>
#include <QNativeGestureEvent>
#include <QTouchEvent>
#include <QScopeGuard>
#include <QWheelEvent>
#include <QTest>

void ApplicationGuiTests::pianoTouchpadInterruptedPinchDropsPendingZoom_data() {
    QTest::addColumn<QEvent::Type>("interruption");
    QTest::newRow("touch-cancel") << QEvent::TouchCancel;
    QTest::newRow("deactivate") << QEvent::WindowDeactivate;
    QTest::newRow("hide") << QEvent::Hide;
}

void ApplicationGuiTests::pianoTouchpadInterruptedPinchDropsPendingZoom() {
    QFETCH(QEvent::Type, interruption);
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    const auto initialX = canvas.scaleX();
    const auto initialY = canvas.scaleY();
    auto *device = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad,
                                           QInputDevice::Capability::Position |
                                               QInputDevice::Capability::MouseEmulation);
    auto touch = QTest::touchEvent(&window, device, false);
    const auto position = canvas.mapToScene(canvas.boundingRect().center()).toPoint();
    const auto first = position - QPoint(100, 60);
    const auto second = position + QPoint(100, 60);
    const auto sendNative = [&](Qt::NativeGestureType type, double value = 0.0) {
        QNativeGestureEvent event(type, device, 2, position, position,
                                    window.mapToGlobal(position), value, {});
        QCoreApplication::sendEvent(&window, &event);
    };
    const auto cancelTouch = [&] {
        QTouchEvent cancel(QEvent::TouchCancel, device);
        QCoreApplication::sendEvent(&window, &cancel);
    };
    const auto cleanup = qScopeGuard(cancelTouch);

    touch.press(0, first).press(1, second).commit();
    sendNative(Qt::BeginNativeGesture);
    sendNative(Qt::ZoomNativeGesture, 0.2);
    QCOMPARE(canvas.scaleX(), initialX);
    QCOMPARE(canvas.scaleY(), initialY);
    if (interruption == QEvent::TouchCancel) {
        cancelTouch();
    } else if (interruption == QEvent::Hide) {
        window.hide();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.requestActivate();
        QTRY_VERIFY(window.isActive());
    } else {
        QEvent deactivate(QEvent::WindowDeactivate);
        QCoreApplication::sendEvent(&window, &deactivate);
    }
    touch.release(0, first).release(1, second).commit();
    sendNative(Qt::EndNativeGesture);
    QCOMPARE(canvas.scaleX(), initialX);
    QCOMPARE(canvas.scaleY(), initialY);

    // Native begin can arrive before the contacts it will use to choose an axis.
    sendNative(Qt::BeginNativeGesture);
    touch.press(0, first).press(1, second).commit();
    const QPoint spread(0, 40);
    touch.move(0, first - spread).move(1, second + spread).commit();
    sendNative(Qt::ZoomNativeGesture, 0.25);
    QTRY_COMPARE(canvas.scaleY(), initialY * 1.25);
    QCOMPARE(canvas.scaleX(), initialX);
    touch.release(0, first - spread).release(1, second + spread).commit();
    sendNative(Qt::EndNativeGesture);
}

void ApplicationGuiTests::pianoTouchpadScrollUsesOneMomentumSource() {
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    const auto position = canvas.mapToScene(canvas.boundingRect().center()).toPoint();
    auto *pad = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad,
                                        QInputDevice::Capability::Position |
                                            QInputDevice::Capability::PixelScroll);
    quint64 timestamp = 100;
    const auto send = [&](Qt::ScrollPhase phase, int pixels = 0) {
        // Cocoa supplies both deltas for a precision-touchpad scroll.
        QWheelEvent event(position, window.mapToGlobal(position), {0, pixels}, {0, pixels * 2},
                          Qt::NoButton, Qt::NoModifier, phase, false,
                          Qt::MouseEventSynthesizedBySystem, pad);
        event.setTimestamp(timestamp += 16);
        QCoreApplication::sendEvent(&window, &event);
    };
    const auto original = canvas.scrollOffset();
    enum class Release { Moving, Stationary, SystemMomentum };
    for (auto release : {Release::Moving, Release::Stationary, Release::SystemMomentum}) {
        canvas.setScrollOffset(original);
        send(Qt::ScrollBegin);
        send(Qt::ScrollUpdate, -30);
        send(Qt::ScrollUpdate, -30);
        QCOMPARE(canvas.scrollOffset().y(), original.y() + 60);
        if (release == Release::Stationary)
            timestamp += 500;
        if (release == Release::SystemMomentum) {
            send(Qt::ScrollMomentum, -10);
            QCOMPARE(canvas.scrollOffset().y(), original.y() + 70);
        }
        send(Qt::ScrollEnd);
        const auto released = canvas.scrollOffset();
        if (release != Release::Moving) {
            QVERIFY(!QTest::qWaitFor([&] { return canvas.scrollOffset() != released; }, 80));
        } else {
            QTRY_VERIFY(canvas.scrollOffset().y() > released.y());
            send(Qt::ScrollBegin);
            const auto caught = canvas.scrollOffset();
            QVERIFY(!QTest::qWaitFor([&] { return canvas.scrollOffset() != caught; }, 80));
            send(Qt::ScrollEnd);
        }
    }
}
