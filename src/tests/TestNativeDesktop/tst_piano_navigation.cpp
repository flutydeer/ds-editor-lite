#include "tst_native_desktop.h"
#include "PianoEditorFixture.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/PointerEvents.h"
#include "../TestSupport/PointerInput.h"

#include "AppContext.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollKeyboardItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneItem.h"
#include "UI/Views/Common/TimelineItem.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorCanvasItem.h"

#include "UI/Views/Common/EditorScrollBars.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QCursor>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTouchEvent>
#include <QWheelEvent>
#include <QNativeGestureEvent>
#include <QPointingDevice>
#include <QtTest/QTest>
#include <QQuickWindow>
#include <QtGui/private/qhighdpiscaling_p.h>
#include <qpa/qwindowsysteminterface.h>

#include <algorithm>
#include <cmath>

using NativePiano::ExistingNoteFixture;
using NativePiano::PianoCanvasWindow;
using NativePiano::resizeCanvasWindow;

void NativeDesktopTests::pianoViewportChangesReachTheNextFrame() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize(38400);
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    // Compare the same scrollbar opacity even when the render loop advances between grabs.
    const auto bars = canvas.findChildren<EditorScrollBar *>();
    for (auto *bar : bars)
        bar->setAnimationEnabled(false);
    const auto grabViewport = [&] {
        for (auto *bar : bars)
            bar->showActivity();
        return canvas.window()->grabWindow();
    };
    const auto initial = grabViewport();
    QVERIFY(!initial.isNull());
    QVERIFY(canvas.setViewScale(2.0, 1.0));
    const auto firstZoom = grabViewport();
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    const auto settledZoom = grabViewport();
    const QRect noteRows(0, initial.height() / 3, initial.width(), initial.height() / 3);
    QVERIFY(settledZoom.copy(noteRows) != initial.copy(noteRows));
    QCOMPARE(firstZoom.copy(noteRows), settledZoom.copy(noteRows));

    const auto originalSize = canvas.size();
    resizeCanvasWindow(canvas, originalSize.toSize() - QSize(180, 0));
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    const auto narrowWidth = grabViewport().width();
    QVERIFY(narrowWidth > 0);
    resizeCanvasWindow(canvas, originalSize.toSize());
    const auto firstResize = grabViewport();
    QCOMPARE(firstResize.size(), settledZoom.size());
    const QRect exposed(narrowWidth, noteRows.y(), settledZoom.width() - narrowWidth,
                        noteRows.height());
    QVERIFY(!exposed.isEmpty());
    QCOMPARE(firstResize.copy(exposed), settledZoom.copy(exposed));
}

void NativeDesktopTests::pianoNavigationInputsReachTheActiveViewport() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    const auto tempoLaneVisible = appOptions->appearance()->showTempoLane;
    const auto signatureLaneVisible = appOptions->appearance()->showTimeSignatureLane;
    const auto timeLaneVisible = appOptions->appearance()->showTimeLane;
    const auto restore = qScopeGuard([&] {
        appOptions->appearance()->showTempoLane = tempoLaneVisible;
        appOptions->appearance()->showTimeSignatureLane = signatureLaneVisible;
        appOptions->appearance()->showTimeLane = timeLaneVisible;
        clipController->setClip(nullptr);
    });
    appOptions->appearance()->showTempoLane = true;
    appOptions->appearance()->showTimeSignatureLane = true;
    appOptions->appearance()->showTimeLane = true;
    TestSupport::PianoRollWindow surface;
    auto &editor = surface.view();
    auto *canvas = editor.canvas();
    auto *keyboard = editor.findChild<PianoKeyboardItem *>("pianoRollKeyView");
    auto *timeline = editor.findChild<TimelineItem *>();
    QVERIFY(canvas && keyboard && timeline);
    auto *clip = dynamic_cast<SingingClip *>(
        *fixture.context->m_appModel->tracks().first()->clips().begin());
    QVERIFY(clip);
    editor.setDataContext(clip);
    TestSupport::placeWindowOnScreen(surface, {1000, 500});
    surface.show();
    surface.requestActivate();
    QTRY_VERIFY(surface.isActive());
    QVERIFY(editor.setViewScale(1, 1));
    QVERIFY(editor.centerAt(1920, 60));
    QSignalSpy frames(canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(canvas, &EditorCanvasItem::backendFailed);
    canvas->requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    const auto before = fixture.context->m_coreRuntime->documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    const QPoint gesturePosition(canvas->width() / 3, canvas->height() / 2);
    const auto tickAtPosition = [&] {
        return canvas->startTick() +
               (canvas->endTick() - canvas->startTick()) * gesturePosition.x() / canvas->width();
    };
    const auto anchorTick = tickAtPosition();
    const auto ticksPerPixel = (canvas->endTick() - canvas->startTick()) / canvas->width();
    const QPointingDevice touchpad(
        QStringLiteral("Test touchpad"), 1, QInputDevice::DeviceType::TouchPad,
        QPointingDevice::PointerType::Finger, QInputDevice::Capability::Position, 2, 0);
    const auto gestureGlobal = canvas->mapToGlobal(gesturePosition);
    const auto gestureScene = canvas->mapToScene(gesturePosition);
    QNativeGestureEvent gesture(Qt::ZoomNativeGesture, &touchpad, 2, gestureScene,
                                gestureScene, gestureGlobal, 0.25, {});
    QApplication::sendEvent(&surface, &gesture);
    QCOMPARE(canvas->scaleX(), 1.25);
    QCOMPARE(canvas->scaleY(), 1.25);
    QVERIFY(std::abs(tickAtPosition() - anchorTick) <= ticksPerPixel);
    const auto wheel = [](QQuickItem &target, int delta = 120, QPoint scenePoint = {}) {
        if (scenePoint.isNull())
            scenePoint = TestSupport::quickCenter(&target);
        QWheelEvent event(scenePoint, target.window()->mapToGlobal(scenePoint), {}, {0, delta},
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        event.setAccepted(false);
        QApplication::sendEvent(target.window(), &event);
        QVERIFY(event.isAccepted());
    };
    const auto horizontal = canvas->scaleX();
    wheel(*timeline);
    QTRY_VERIFY(canvas->scaleX() > horizontal);
    const auto vertical = canvas->scaleY();
    wheel(*keyboard);
    QTRY_VERIFY(canvas->scaleY() > vertical);
    const auto centerKey = canvas->centerKeyIndex();
    wheel(*canvas);
    QTRY_VERIFY(canvas->centerKeyIndex() != centerKey);
    const QList<InfoLaneItem *> lanes{
        editor.findChild<InfoLaneItem *>("pianoRollTempoLane"),
        editor.findChild<InfoLaneItem *>("pianoRollTimeSignatureLane"),
        editor.findChild<InfoLaneItem *>("pianoRollTimeLane")};
    QVERIFY(editor.setViewScale(1.75, canvas->scaleY()));
    for (auto *lane : lanes) {
        QVERIFY(lane && lane->isVisible());
        // Isolate each lane wheel from the previous input's viewport animation.
        QVERIFY(editor.centerAt(1920, 60));
        editor.setHorizontalBarValue(64);
        const auto previousKey = canvas->centerKeyIndex();
        const QPointF previousTimeRange(canvas->startTick(), canvas->endTick());
        QVERIFY(std::abs(previousTimeRange.x() - std::round(previousTimeRange.x())) > 0.1);
        const QPointF previousScale(canvas->scaleX(), canvas->scaleY());
        wheel(*lane);
        QTRY_VERIFY(canvas->centerKeyIndex() != previousKey);
        QCOMPARE(QPointF(canvas->startTick(), canvas->endTick()), previousTimeRange);
        QCOMPARE(QPointF(canvas->scaleX(), canvas->scaleY()), previousScale);
    }
    QVERIFY(editor.centerAt(1920, 60));
    const auto bars = canvas->findChildren<EditorScrollBar *>();
    for (const auto orientation : {Qt::Horizontal, Qt::Vertical}) {
        const auto found = std::find_if(bars.begin(), bars.end(), [&](const auto *bar) {
            return bar->orientation() == orientation;
        });
        QVERIFY(found != bars.end());
        auto *bar = *found;
        QTRY_VERIFY(bar->isVisible() && bar->maximum() > 0);
        const auto barValue = bar->value();
        const auto previousTick = canvas->startTick();
        const auto previousKey = canvas->centerKeyIndex();
        wheel(*canvas, -120, bar->mapToScene(bar->boundingRect().center()).toPoint());
        QTRY_VERIFY(bar->value() > barValue);
        // Scrollbar offsets have integer logical-pixel precision.
        if (bar->orientation() == Qt::Horizontal) {
            QTRY_VERIFY(canvas->startTick() > previousTick);
            QVERIFY(std::abs(canvas->centerKeyIndex() - previousKey) *
                        ClipEditorGlobal::noteHeight * canvas->scaleY() <=
                    1.0);
            bar->setValue(0);
            const auto initialTick = canvas->startTick();
            const QPoint grip = bar->mapToScene({12, 12}).toPoint();
            const QPoint outside = grip + QPoint(74, -38);
            const QPointingDevice pen(
                QStringLiteral("Scroll pen"), 8, QInputDevice::DeviceType::Stylus,
                QPointingDevice::PointerType::Pen,
                QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
            QVERIFY(TestSupport::sendTabletEvent(surface, pen, QEvent::TabletPress, grip, 0.8,
                                                 Qt::LeftButton, Qt::LeftButton));
            QVERIFY(TestSupport::sendTabletEvent(surface, pen, QEvent::TabletMove, outside, 0.8,
                                                 Qt::NoButton, Qt::LeftButton));
            QVERIFY(TestSupport::sendTabletEvent(surface, pen, QEvent::TabletRelease, outside, 0,
                                                 Qt::LeftButton, Qt::NoButton));
            QTRY_VERIFY(canvas->startTick() > initialTick);
        } else {
            QTRY_VERIFY(canvas->centerKeyIndex() < previousKey);
            QVERIFY(std::abs(canvas->startTick() - previousTick) <=
                    (canvas->endTick() - canvas->startTick()) / canvas->width());
        }
    }
    const auto press = canvas->boundingRect().toRect().center();
    const auto destination = press - QPoint(40, 20);
    auto *touchDevice = QTest::createTouchDevice();
    const auto stopPointer = qScopeGuard([&] {
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(canvas->window(), &deactivate);
    });
    const auto sample = [&](ulong timestamp, QEventPoint::State state, const QPoint &position) {
        QWindowSystemInterface::TouchPoint point;
        point.state = state;
        point.area.setSize({4, 4});
        point.area.moveCenter(QHighDpi::toNativePixels(canvas->mapToGlobal(position), &surface));
        point.pressure = state == QEventPoint::State::Released ? 0 : 1;
        QWindowSystemInterface::handleTouchEvent<QWindowSystemInterface::SynchronousDelivery>(
            &surface, timestamp, touchDevice, {point});
    };
    for (const bool glides : {true, false}) {
        canvas->interruptNavigation();
        QVERIFY(editor.centerAt(1920, 60));
        const auto touchStartTick = canvas->startTick();
        const auto touchCenterKey = canvas->centerKeyIndex();
        const ulong startedAt = glides ? 1000 : 2000;
        const ulong liftAt = startedAt + (glides ? 30 : 800);
        sample(startedAt, QEventPoint::State::Pressed, press);
        sample(liftAt, QEventPoint::State::Updated, destination);
        sample(liftAt + 1, QEventPoint::State::Released, destination);
        const auto releasedTick = canvas->startTick();
        QVERIFY(releasedTick > touchStartTick);
        QVERIFY(canvas->centerKeyIndex() < touchCenterKey);
        const auto moved = [&] { return canvas->startTick() > releasedTick; };
        if (glides) {
            QTRY_VERIFY(moved());
            sample(liftAt + 2, QEventPoint::State::Pressed, press);
            const auto caught = canvas->scrollOffset();
            QVERIFY(!QTest::qWaitFor([&] { return canvas->scrollOffset() != caught; }, 80));
            QWindowSystemInterface::handleTouchCancelEvent<
                QWindowSystemInterface::SynchronousDelivery>(&surface, touchDevice);
        } else {
            QVERIFY(!QTest::qWaitFor(moved, 100));
        }
        QVERIFY(!editSessionManager->hasActiveTransaction());
    }
    const auto previousFrame = frames.size();
    canvas->requestFrame();
    QTRY_VERIFY(frames.size() > previousFrame);
    QCOMPARE(fixture.context->m_coreRuntime->documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::touchpadGesturesNavigateWithoutEditing_data() {
    QTest::addColumn<bool>("tracks");
    QTest::addColumn<Qt::Orientations>("axes");
    for (const bool tracks : {false, true}) {
        const auto editor = tracks ? "tracks" : "piano";
        QTest::newRow(qPrintable(QStringLiteral("%1-pan").arg(editor)))
            << tracks << Qt::Orientations{};
        QTest::newRow(qPrintable(QStringLiteral("%1-horizontal").arg(editor)))
            << tracks << Qt::Orientations(Qt::Horizontal);
        QTest::newRow(qPrintable(QStringLiteral("%1-vertical").arg(editor)))
            << tracks << Qt::Orientations(Qt::Vertical);
        QTest::newRow(qPrintable(QStringLiteral("%1-diagonal").arg(editor)))
            << tracks << (Qt::Horizontal | Qt::Vertical);
    }
}

void NativeDesktopTests::touchpadGesturesNavigateWithoutEditing() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    QFETCH(bool, tracks);
    QFETCH(Qt::Orientations, axes);
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    auto &runtime = *fixture.context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    historyManager->reset();

    const auto exercise = [&](QQuickWindow &surface, auto &canvas, double verticalCenter) {
        TestSupport::placeWindowOnScreen(surface, {900, 450});
        surface.show();
        surface.requestActivate();
        QVERIFY(QTest::qWaitForWindowExposed(&surface));
        QTRY_VERIFY(surface.isActive());
        QVERIFY(canvas.setViewScale(1, 1));
        QVERIFY(canvas.centerAt(1920, verticalCenter));
        QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
        QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
        canvas.requestFrame();
        QTRY_VERIFY(!frames.isEmpty());
        auto *device = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad,
                                              QInputDevice::Capability::Position |
                                                  QInputDevice::Capability::MouseEmulation);
        const auto position = canvas.boundingRect().toRect().center();
        const auto global = canvas.mapToGlobal(position);
        if (!axes) {
            const auto beforeTick = canvas.startTick();
            const auto pan = [&](Qt::ScrollPhase phase, QPoint pixels = {}) {
                QWheelEvent wheel(canvas.mapToScene(position), global, pixels, {}, Qt::NoButton,
                                  Qt::NoModifier, phase, false, Qt::MouseEventNotSynthesized, device);
                QCoreApplication::sendEvent(&surface, &wheel);
            };
            pan(Qt::ScrollBegin, {-20, 0});
            pan(Qt::ScrollUpdate, {-20, 0});
            pan(Qt::ScrollUpdate, {-20, 0});
            QVERIFY(canvas.startTick() > beforeTick);
            pan(Qt::ScrollEnd);

            canvas.setScrollOffset({0, canvas.scrollOffset().y()});
            const auto edgeTick = canvas.startTick();
            const auto atEdge = frames.size();
            pan(Qt::ScrollBegin, {80, 0});
            QVERIFY(canvas.startTick() < edgeTick);
            QVERIFY(canvas.scrollOffset().x() > -80);
            QTRY_VERIFY(frames.size() > atEdge);
            pan(Qt::ScrollEnd);
            QTRY_COMPARE(canvas.startTick(), edgeTick);
            QCOMPARE(canvas.scrollOffset().x(), 0.);
            QVERIFY(failed.isEmpty());
            return;
        }
        auto touch = QTest::touchEvent(canvas.window(), device, false);
        const auto cleanup = qScopeGuard([&] {
            QTouchEvent cancel(QEvent::TouchCancel, device);
            QApplication::sendEvent(canvas.window(), &cancel);
        });
        const QPoint first(250, 120);
        const QPoint second(450, 320);
        const QPoint delta(axes.testFlag(Qt::Horizontal) ? 40 : 0,
                           axes.testFlag(Qt::Vertical) ? 40 : 0);
        const auto tickAtPosition = [&] {
            return canvas.startTick() +
                   (canvas.endTick() - canvas.startTick()) * position.x() / canvas.width();
        };
        const auto anchorTick = tickAtPosition();
        const auto ticksPerPixel = (canvas.endTick() - canvas.startTick()) / canvas.width();
        const auto sendNative = [&](Qt::NativeGestureType type, double value = 0.0) {
            QNativeGestureEvent event(type, device, 2, position, position, global, value, {});
            QVERIFY(QApplication::sendEvent(canvas.window(), &event));
        };
        touch.press(0, first).commit();
        touch.stationary(0).press(1, second).commit();
        sendNative(Qt::BeginNativeGesture);
        touch.move(0, first - delta).move(1, second + delta).commit();
        QCOMPARE(canvas.scaleX(), 1.0);
        QCOMPARE(canvas.scaleY(), 1.0);
        QVERIFY(!EditorPointer::isTouchStreamActive());
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QTest::qWait(20);
        sendNative(Qt::ZoomNativeGesture, 0.25);
        // Quick can deliver the contacts that identify the pinch axis on the next frame.
        QTRY_COMPARE(canvas.scaleX(), axes.testFlag(Qt::Horizontal) ? 1.25 : 1.0);
        QTRY_COMPARE(canvas.scaleY(), axes.testFlag(Qt::Vertical) ? 1.25 : 1.0);
        QVERIFY(qAbs(tickAtPosition() - anchorTick) <= ticksPerPixel);
        touch.stationary(0).release(1, second + delta).commit();
        touch.release(0, first - delta).commit();
        sendNative(Qt::EndNativeGesture);
        // Zoom stops with the gesture: only panning coasts.
        QTest::qWait(60);
        QCOMPARE(canvas.scaleX(), axes.testFlag(Qt::Horizontal) ? 1.25 : 1.0);
        QCOMPARE(canvas.scaleY(), axes.testFlag(Qt::Vertical) ? 1.25 : 1.0);
        QVERIFY(failed.isEmpty());
    };
    if (tracks) {
        TestSupport::TrackCanvasWindow surface;
        exercise(surface, surface.canvas(), 0.5);
    } else {
        PianoCanvasWindow surface;
        auto &canvas = *surface.canvas;
        auto *clip = dynamic_cast<SingingClip *>(
            *fixture.context->m_appModel->tracks().first()->clips().begin());
        QVERIFY(clip);
        canvas.setDataContext(clip);
        exercise(surface, canvas, 60);
    }
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
}
