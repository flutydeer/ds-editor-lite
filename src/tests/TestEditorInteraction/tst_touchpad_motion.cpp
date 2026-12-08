#include "tst_editor_interaction.h"

#include "UI/Views/Common/EditorTouchpadMotion.h"

#include <QTest>

#include <array>
#include <cmath>

namespace {
    // Contact positions are pad surface units: one unit is 0.01 mm.
    constexpr double kUnitToPixel = EditorTouchpadMotion::kPixelsPerContactUnit;
    // Wide enough apart to be measured at all.
    constexpr double kSpan = 2000.0;
} // namespace

// The frame that starts a stroke has nothing to compare against, so it only
// arms the reference and reports no motion.
void EditorInteractionTests::touchpadTheFirstFrameOnlyEstablishesTheReference() {
    EditorTouchpadMotion motion;
    QVERIFY(!motion.update({0.0, 0.0}, {kSpan, 0.0}).has_value());
}

// A two-finger swipe reports the centroid travel in logical pixels, scaled by
// the documented pad-to-pixel factor.
void EditorInteractionTests::touchpadCentroidTravelBecomesPanInLogicalPixels() {
    EditorTouchpadMotion motion;
    (void) motion.update({0.0, 0.0}, {kSpan, 0.0});

    // Both contacts move 400 units down: the span is unchanged.
    const auto delta = motion.update({0.0, 400.0}, {kSpan, 400.0});
    QVERIFY(delta.has_value());
    QVERIFY(std::abs(delta->pan.x()) < 1e-9);
    QVERIFY(std::abs(delta->pan.y() - 400.0 * kUnitToPixel) < 1e-9);
    QCOMPARE(delta->zoom, 1.0);
}

// Fingers moving apart report the span ratio, which is what the viewport
// multiplies its zoom by. The stroke has to be recognised as a pinch first, so
// the catch is that the change is reported from the frame the classification
// settles on.
void EditorInteractionTests::touchpadSpanRatioBecomesZoom() {
    EditorTouchpadMotion motion;
    double spread = kSpan / 2.0;
    (void) motion.update({-spread, 0.0}, {spread, 0.0});

    double zoom = 1.0;
    for (int frame = 0; frame < EditorTouchpadMotion::kClassificationFrames; ++frame) {
        spread *= 1.1;
        const auto delta = motion.update({-spread, 0.0}, {spread, 0.0});
        QVERIFY(delta.has_value());
        QVERIFY(delta->pan.isNull());
        if (delta->zoom != 1.0)
            zoom = delta->zoom;
    }
    QVERIFY(zoom > 1.0);
}

// The pad jitters the distance between the contacts by a couple of percent while
// the fingers travel together. That must never register as zooming: it is the
// signal a two-finger pan is made of.
void EditorInteractionTests::touchpadSpanJitterDuringAPanDoesNotZoom() {
    EditorTouchpadMotion motion;
    (void) motion.update({0.0, 0.0}, {kSpan, 0.0});

    const std::array<double, 6> jitter{1.02, 0.98, 1.01, 0.985, 1.025, 0.99};
    for (int index = 0; index < int(jitter.size()); ++index) {
        const double spread = kSpan * jitter[index] / 2.0;
        const double travel = 200.0 * (index + 1);
        const auto delta = motion.update({travel, -spread}, {travel, spread});
        QVERIFY(delta.has_value());
        QCOMPARE(delta->zoom, 1.0);
    }
}

// The platform sends one pointer message per contact and each of them carries the
// whole frame, so a frame can reach the tracker twice. The repeat must not read as
// a frame where the contacts did not move, which would break the run of consistent
// changes a pinch is recognised by.
void EditorInteractionTests::touchpadAFrameDeliveredTwiceStillPinches() {
    EditorTouchpadMotion motion;
    double spread = kSpan / 2.0;
    (void) motion.update({-spread, 0.0}, {spread, 0.0});

    double zoom = 1.0;
    for (int frame = 0; frame < EditorTouchpadMotion::kClassificationFrames; ++frame) {
        spread *= 1.12;
        const auto first = motion.update({-spread, 0.0}, {spread, 0.0});
        const auto repeat = motion.update({-spread, 0.0}, {spread, 0.0});
        QVERIFY(first.has_value());
        QVERIFY(repeat.has_value());
        QCOMPARE(repeat->zoom, 1.0);
        QVERIFY(repeat->pan.isNull());
        if (first->zoom != 1.0)
            zoom = first->zoom;
    }
    QVERIFY(zoom > 1.0);
}

// A swipe keeps the span, so it must not leak a zoom the user did not make.
void EditorInteractionTests::touchpadAParallelSwipeDoesNotZoom() {
    EditorTouchpadMotion motion;
    (void) motion.update({0.0, 0.0}, {kSpan, 0.0});

    const auto delta = motion.update({120.0, 300.0}, {kSpan + 120.0, 300.0});
    QVERIFY(delta.has_value());
    QCOMPARE(delta->zoom, 1.0);
}

// Two contacts almost on top of each other make the ratio meaningless, so a
// frame in that range is reported as no motion at all rather than as a wild
// zoom.
void EditorInteractionTests::touchpadTinySpansAreIgnored() {
    EditorTouchpadMotion motion;
    (void) motion.update({0.0, 0.0}, {kSpan, 0.0});

    const double tiny = EditorTouchpadMotion::kMinSpanUnits / 2.0;
    QVERIFY(!motion.update({0.0, 0.0}, {tiny, 0.0}).has_value());
}

// A new stroke must not be measured against the previous stroke's positions.
void EditorInteractionTests::touchpadResetForgetsTheReference() {
    EditorTouchpadMotion motion;
    (void) motion.update({0.0, 0.0}, {kSpan, 0.0});
    motion.reset();
    QVERIFY(!motion.update({5000.0, 5000.0}, {5000.0 + kSpan, 5000.0}).has_value());
}
