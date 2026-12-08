#include "tst_editor_interaction.h"

#include "UI/Views/Common/EditorTouchpadMotion.h"

#include <QTest>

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
// multiplies its zoom by.
void EditorInteractionTests::touchpadSpanRatioBecomesZoom() {
    EditorTouchpadMotion motion;
    (void) motion.update({-kSpan / 2.0, 0.0}, {kSpan / 2.0, 0.0});

    // The span doubles, the centroid stays put.
    const auto delta = motion.update({-kSpan, 0.0}, {kSpan, 0.0});
    QVERIFY(delta.has_value());
    QCOMPARE(delta->zoom, 2.0);
    QVERIFY(delta->pan.isNull());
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
