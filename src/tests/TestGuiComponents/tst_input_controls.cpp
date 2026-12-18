#include "tst_gui_components.h"

#include <lite/GUI/Controls/MixerSliderItem.h>
#include <QQuickWindow>

#include <QApplication>
#include <QCursor>
#include <QMouseEvent>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTouchEvent>
#include <QtTest/QTest>

void GuiComponentTests::mixerSliderDragsCommitAndDoubleClickResets_data() {
    QTest::addColumn<bool>("vertical");
    QTest::addColumn<bool>("touch");
    QTest::newRow("gain-fader") << true << false;
    QTest::newRow("pan-slider") << false << false;
    QTest::newRow("gain-touch") << true << true;
    QTest::newRow("pan-touch") << false << true;
}

void GuiComponentTests::mixerSliderDragsCommitAndDoubleClickResets() {
    QFETCH(bool, vertical);
    QFETCH(bool, touch);
    const auto originalCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(originalCursor); });
    QQuickWindow window;
    window.resize(vertical ? QSize(64, 220) : QSize(220, 24));
    MixerSliderItem slider(window.contentItem());
    slider.setKind(vertical ? MixerSliderItem::Gain : MixerSliderItem::Pan);
    slider.setSize(window.size());
    const QPoint press = vertical ? QPoint(32, 199) : QPoint(110, 12);
    const QPoint release = vertical ? QPoint(32, 120) : QPoint(160, 12);
    const double initialValue = vertical ? -54. : 0.;
    const double externalValue = vertical ? -12. : -0.3;
    slider.setValue(initialValue);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QSignalSpy moved(&slider, &MixerSliderItem::previewed);
    QSignalSpy changed(&slider, &MixerSliderItem::valueChanged);
    auto *touchDevice = QTest::createTouchDevice();
    auto gesture = QTest::touchEvent(&window, touchDevice, false);
    slider.setValue(externalValue);
    const auto changesBeforeReset = changed.count();
    if (!touch && vertical) {
        const QPoint outsideThumb(window.width() / 2, window.height() / 10);
        QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, outsideThumb);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, outsideThumb);
        QCOMPARE(slider.value(), externalValue);
        QCOMPARE(changed.count(), changesBeforeReset);
    }
    const auto center = slider.property("thumbRect").toRectF().center();
    auto resetPoint = touch ? slider.boundingRect().center().toPoint() : center.toPoint();
    if (touch) {
        gesture.press(0, resetPoint).commit();
        gesture.release(0, resetPoint).commit();
    } else {
        const auto offCenter = resetPoint + (vertical ? QPoint(0, 9) : QPoint(36, 0));
        QTest::mousePress(&window, Qt::LeftButton, {}, offCenter, 1);
        // Round after mapping, since the window origin can be fractional.
        if (QCursor::pos() == slider.mapToGlobal(center).toPoint()) {
            resetPoint = slider.mapFromGlobal(QCursor::pos()).toPoint();
            QTest::mouseMove(&window, resetPoint, 1);
        } else {
            resetPoint = offCenter;
        }
        QTest::mouseRelease(&window, Qt::LeftButton, {}, resetPoint, 1);
    }
    QCOMPARE(slider.value(), externalValue);
    QCOMPARE(changed.count(), changesBeforeReset);
    if (touch) {
        gesture.press(0, resetPoint).commit();
        gesture.release(0, resetPoint).commit();
    } else {
        QTest::mouseClick(&window, Qt::LeftButton, {}, resetPoint);
    }
    QCOMPARE(slider.value(), 0.0);
    QCOMPARE(slider.sliderPosition(), 0.0);
    QCOMPARE(changed.count(), changesBeforeReset + 1);
    QVERIFY(moved.isEmpty());
    slider.setValue(initialValue);
    for (int step = 0; step < 2; ++step) {
        const auto from = step == 0 ? press : release;
        const auto to = step == 0 ? release : release + (release - press) / 2;
        const auto releaseInput = [&] {
            if (touch) gesture.release(0, to).commit();
            else QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, to);
        };
        const auto cleanup = qScopeGuard([&] {
            if (slider.isPressed()) releaseInput();
        });
        const auto oldValue = slider.value();
        const auto previousMoves = moved.count();
        const auto previousChanges = changed.count();
        if (touch) {
            gesture.press(0, from).commit();
            QCOMPARE(slider.value(), oldValue);
            gesture.move(0, to).commit();
        } else {
            QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, from);
            QCOMPARE(slider.value(), oldValue);
            QTest::mouseMove(&window, to);
        }
        QTRY_VERIFY2(moved.count() > previousMoves, "Dragging the slider must preview the change");
        QCOMPARE(changed.count(), previousChanges);
        const auto preview = slider.sliderPosition();
        QVERIFY(preview > oldValue);
        QCOMPARE(moved.last().first().toDouble(), preview);
        releaseInput();
        QCOMPARE(slider.value(), preview);
        QCOMPARE(changed.count(), previousChanges + 1);
        QCOMPARE(changed.last().first().toDouble(), preview);
    }
    const auto completedMoves = moved.count();
    const auto changesBeforeExternal = changed.count();
    slider.setValue(externalValue);
    QCOMPARE(slider.value(), externalValue);
    QCOMPARE(changed.count(), changesBeforeExternal + 1);
    QCOMPARE(changed.last().first().toDouble(), externalValue);
    QCOMPARE(moved.count(), completedMoves);

    slider.setValue(initialValue);
    const auto changesBeforeCancel = changed.count();
    QSignalSpy cancelled(&slider, &MixerSliderItem::previewCancelled);
    if (touch) {
        gesture.press(0, press).commit();
        gesture.move(0, release).commit();
    } else {
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(&window, release);
    }
    QTRY_VERIFY(slider.sliderPosition() > initialValue);
    if (touch) {
        QTouchEvent interrupted(QEvent::TouchCancel, touchDevice);
        QApplication::sendEvent(&window, &interrupted);
        gesture.release(0, release).commit();
    } else {
        QTest::keyClick(&window, Qt::Key_Escape);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, release);
    }
    QCOMPARE(cancelled.count(), 1);
    QCOMPARE(slider.sliderPosition(), initialValue);
    QCOMPARE(slider.value(), initialValue);
    QCOMPARE(changed.count(), changesBeforeCancel);
    if (touch) {
        const auto increment = vertical ? QPoint(0, -4) : QPoint(6, 0);
        for (int i = 0; i < 2; ++i) {
            const auto previous = slider.value();
            const auto from = press + i * increment;
            const auto to = from + increment;
            gesture.press(0, from).commit();
            gesture.move(0, to).commit();
            QTRY_VERIFY(slider.sliderPosition() > previous);
            gesture.release(0, to).commit();
            QVERIFY(slider.value() > previous);
        }
    } else {
        // Qt delivers unhandled tablet input as mouse events carrying the pen device.
        const QPointingDevice pen(
            QStringLiteral("Mixer pen"), 1, QInputDevice::DeviceType::Stylus,
            QPointingDevice::PointerType::Pen, QInputDevice::Capability::Position, 1, 1);
        const auto sendPen = [&](QEvent::Type type, QPointF point) {
            QMouseEvent event(type, point, window.mapToGlobal(point),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                              Qt::NoModifier, &pen);
            QApplication::sendEvent(&window, &event);
        };
        const auto offset = vertical ? QPoint(0, 8) : QPoint(-36, 0);
        const auto start = press + offset;
        const auto end = start + (vertical ? QPoint(0, -5) : QPoint(21, 0));
        sendPen(QEvent::MouseButtonPress, start);
        sendPen(QEvent::MouseMove, start + QPointF(0.25, 0.25));
        QCOMPARE(slider.sliderPosition(), initialValue);
        sendPen(QEvent::MouseMove, end);
        sendPen(QEvent::MouseButtonRelease, end);
        const auto afterDrag = slider.value();
        QVERIFY(afterDrag > initialValue);
        const auto tap = slider.property("thumbRect").toRectF().center() + offset;
        sendPen(QEvent::MouseButtonPress, tap);
        sendPen(QEvent::MouseButtonRelease, tap);
        QCOMPARE(slider.value(), afterDrag);
        sendPen(QEvent::MouseButtonPress, tap + QPointF(1, 0));
        sendPen(QEvent::MouseButtonRelease, tap + QPointF(1, 0));
        QCOMPARE(slider.value(), 0.);
    }
}
