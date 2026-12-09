#include "tst_editor_interaction.h"

#include "UI/Views/Common/EditorTouchpadGestureLock.h"

#include <QTest>

#include <cmath>

namespace {
    using EditorTouchpadGestureLock::Frame;
    using EditorTouchpadGestureLock::Lock;
    using EditorTouchpadGestureLock::Modality;

    // Contact travel that clears the pan slop comfortably, in himetric units.
    constexpr double kTravel = 200.0;
} // namespace

void EditorInteractionTests::touchpadGestureLockFramesAScrollOnce() {
    Lock lock;
    lock.begin();

    const auto first = lock.update(Frame{0.0, 0.0, 1.0});
    QCOMPARE(first.pan, QPointF());
    QVERIFY(!first.beginScroll);

    const auto moving = lock.update(Frame{kTravel, 0.0, 1.0});
    QVERIFY(moving.beginScroll);
    QCOMPARE(moving.pan, QPointF(kTravel, 0.0));
    QCOMPARE(moving.zoom, 1.0);
    QCOMPARE(lock.modality(), Modality::Scroll);

    const auto later = lock.update(Frame{kTravel * 2.0, 0.0, 1.0});
    QVERIFY(!later.beginScroll);
    QCOMPARE(later.pan, QPointF(kTravel, 0.0));
}

void EditorInteractionTests::touchpadGestureLockHoldsUnderThePanSlop() {
    Lock lock;
    lock.begin();

    const auto nudged = lock.update(Frame{1.0, -1.0, 1.0});
    QCOMPARE(nudged.pan, QPointF());
    QVERIFY(!nudged.beginScroll);
    QCOMPARE(lock.modality(), Modality::None);
}

// A pinch is terminal: once the gesture scales, the translation the platform
// reports along with it is dropped for the rest of the gesture.
void EditorInteractionTests::touchpadGestureLockLatchesZoomAndDropsTranslation() {
    Lock lock;
    lock.begin();
    (void) lock.update(Frame{kTravel, 0.0, 1.0});

    const auto pinch = lock.update(Frame{kTravel, 0.0, 1.05});
    QVERIFY(pinch.beginZoom);
    QVERIFY(pinch.endScroll);
    QVERIFY(std::abs(pinch.zoom - 1.05) < 1e-9);
    QCOMPARE(pinch.pan, QPointF());
    QCOMPARE(lock.modality(), Modality::Zoom);

    // Platform noise beside the pinch stays translation, and translation must not
    // reach the view anymore.
    const auto noise = lock.update(Frame{kTravel * 3.0, 0.0, 1.05});
    QCOMPARE(noise.pan, QPointF());
    QCOMPARE(noise.zoom, 1.0);
    QCOMPARE(lock.modality(), Modality::Zoom);

    // Shrinking the span zooms out instead of returning to scrolling.
    const auto shrinking = lock.update(Frame{kTravel * 3.0, 0.0, 0.9});
    QVERIFY(std::abs(shrinking.zoom - (0.9 / 1.05)) < 1e-9);
    QVERIFY(!shrinking.beginZoom);
    QCOMPARE(lock.modality(), Modality::Zoom);
}

void EditorInteractionTests::touchpadGestureLockAccumulatesScaleUnderTheStep() {
    Lock lock;
    lock.begin();

    // Each frame moves the scale less than the step, so nothing is emitted until
    // the accumulated change crosses it. Nothing may be lost on the way.
    double scale = 1.0;
    double emitted = 1.0;
    for (int frame = 0; frame < 4; ++frame) {
        scale *= 1.001;
        const auto step = lock.update(Frame{0.0, 0.0, scale});
        if (step.zoom != 1.0)
            emitted = step.zoom;
    }
    QVERIFY(emitted > 1.0);
    QCOMPARE(lock.modality(), Modality::Zoom);
}

// The slop is a hold measured from where the gesture started, not a floor on each
// frame's travel: a slow pan whose frames each move less than the slop still
// starts scrolling once their total crosses it, and the held travel is not lost.
void EditorInteractionTests::touchpadGestureLockAccumulatesPanUnderTheSlop() {
    Lock lock;
    lock.begin();

    const double perFrame = EditorTouchpadGestureLock::kPanSlop / 4.0;
    double travel = 0.0;
    for (int frame = 0; frame < 3; ++frame) {
        travel += perFrame;
        const auto step = lock.update(Frame{travel, 0.0, 1.0});
        QVERIFY(!step.beginScroll);
        QCOMPARE(step.pan, QPointF());
        QCOMPARE(lock.modality(), Modality::None);
    }

    travel += perFrame * 2.0;
    const auto started = lock.update(Frame{travel, 0.0, 1.0});
    QVERIFY(started.beginScroll);
    QVERIFY(std::abs(started.pan.x() - travel) < 1e-9);
    QCOMPARE(started.pan.y(), 0.0);
    QCOMPARE(lock.modality(), Modality::Scroll);
}

void EditorInteractionTests::touchpadGestureLockFinishReportsTheOpenStreams() {
    Lock lock;
    lock.begin();
    (void) lock.update(Frame{kTravel, 0.0, 1.0});

    const auto scrollEnd = lock.finish();
    QVERIFY(scrollEnd.endScroll);
    QVERIFY(!scrollEnd.endZoom);
    QCOMPARE(lock.modality(), Modality::None);

    lock.begin();
    (void) lock.update(Frame{0.0, 0.0, 1.2});
    const auto zoomEnd = lock.finish();
    QVERIFY(zoomEnd.endZoom);
    QVERIFY(!zoomEnd.endScroll);
}
