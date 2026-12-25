#include "tst_editor_interaction.h"

#include "UI/Views/Common/AutoPageTurnAnimator.h"
#include "UI/Views/Common/AutoPageTurnUtils.h"
#include "UI/Views/Common/EditorViewportController.h"

#include <QtTest/QTest>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
    constexpr double frameSeconds = 1.0 / 60.0;
    constexpr qint64 frameNs = 16666667;
    constexpr qint64 cooldownNs = 2'000'000'000;
    constexpr int cooldownFrames = static_cast<int>((cooldownNs + frameNs - 1) / frameNs);

    struct PageAnimationRun {
        EditorViewportController viewport;
        qint64 nowNs = 0;
        AutoPageTurnAnimator animator{&viewport, [this] { return nowNs; }};
        double tick = 0.0;
        double ticksPerFrame = 0.0;
        std::vector<double> offsets;
        int frameCount = 0;
        int triggerFrame = -1;
        int finishFrame = -1;
        double finishTick = 0.0;
        double finishStartTick = 0.0;

        explicit PageAnimationRun(const AppOptionsGlobal::AutoPageTurnAnimation mode,
                                  const int ratioPercent, const double pageSeconds = 3.0) {
            viewport.setEnsureContentFillsViewport(false, false);
            viewport.setContentTickRange(0.0, 200000.0);
            viewport.setVerticalContent(8.0, 40.0);
            viewport.setViewportSize({1000.0, 400.0});
            viewport.setScale(1.0, 1.0, {});
            animator.setAnimationEnabled(true);
            animator.setTimeScale(1.0);
            animator.setMode(mode);
            animator.setRatioPercent(ratioPercent);
            animator.setActive(true);
            const double width = viewport.endTick() - viewport.startTick();
            ticksPerFrame = width * frameSeconds / pageSeconds;
            animator.onPlaybackPosition(tick, true, true);
            offsets.push_back(viewport.horizontalOffset());
        }

        void run(const int frames) {
            for (int i = 0; i < frames; ++i) {
                step();
            }
        }

        void step(const bool userNavigating = false) {
            ++frameCount;
            feed(static_cast<double>(frameCount) * ticksPerFrame,
                 static_cast<qint64>(frameCount) * frameNs, userNavigating);
        }

        void feed(const double nextTick, const qint64 nextNow, const bool userNavigating = false) {
            tick = nextTick;
            nowNs = nextNow;
            const bool wasFlipping = animator.isFastFlipping();
            animator.onPlaybackPosition(tick, true, false, userNavigating);
            if (!wasFlipping && animator.isFastFlipping() && triggerFrame < 0)
                triggerFrame = frameCount;
            if (wasFlipping && !animator.isFastFlipping() && finishFrame < 0) {
                finishFrame = frameCount;
                finishTick = tick;
                finishStartTick = viewport.startTick();
            }
            offsets.push_back(viewport.horizontalOffset());
        }

        [[nodiscard]] double widthTicks() const {
            return viewport.endTick() - viewport.startTick();
        }
    };

    double averageVelocity(const std::vector<double> &offsets, const int firstFrame,
                           const int count) {
        const double first = offsets.at(static_cast<size_t>(firstFrame));
        const double last = offsets.at(static_cast<size_t>(firstFrame + count));
        return (last - first) / count;
    }
}

void EditorInteractionTests::autoPageTurnTriggersAtRatio() {
    QCOMPARE(AutoPageTurnUtils::nextPageStart(1000.0, 2000.0, 1801.0, false, 0.8), 1800.0);
    QCOMPARE(AutoPageTurnUtils::nextPageStart(1000.0, 2000.0, 1750.0, false, 0.8), std::nullopt);
    QCOMPARE(AutoPageTurnUtils::nextPageStart(1000.0, 2000.0, 2700.0, false, 0.8), 2700.0);
    QCOMPARE(AutoPageTurnUtils::nextPageStart(1000.0, 2000.0, 2700.0, true, 0.8), 1800.0);
    QCOMPARE(AutoPageTurnUtils::nextPageStart(1000.0, 2000.0, 950.0, false, 0.8), 950.0);
    QCOMPARE(AutoPageTurnUtils::nextPageStart(1000.0, 2000.0, 2001.0, false), 2000.0);
}

void EditorInteractionTests::autoPageTurnFlipAndScrollKeepsVelocityContinuous() {
    for (const int ratio : {80, 90, 100}) {
        PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, ratio);
        const double width = run.widthTicks();
        const double slowPixelsPerFrame = AutoPageTurnUtils::slowScrollFraction *
                                          run.ticksPerFrame / width *
                                          run.viewport.viewportSize().width();
        run.run(420);
        QVERIFY2(run.triggerFrame > 0, "the page turn must trigger");
        QVERIFY2(run.finishFrame > run.triggerFrame,
                 qPrintable(QStringLiteral("fast flip frames trigger=%1 finish=%2")
                                .arg(run.triggerFrame)
                                .arg(run.finishFrame)));
        QVERIFY2(
            run.finishFrame > 0 && run.finishFrame < 420,
            qPrintable(QStringLiteral("fast flip must settle, finish=%1").arg(run.finishFrame)));

        const int trigger = run.triggerFrame;
        const double before = averageVelocity(run.offsets, trigger - 4, 4);
        QVERIFY2(std::abs(before - slowPixelsPerFrame) < 1.2,
                 qPrintable(QStringLiteral("slow drift before trigger: %1 expected %2")
                                .arg(before)
                                .arg(slowPixelsPerFrame)));
        const double after = run.offsets[static_cast<size_t>(trigger + 1)] -
                             run.offsets[static_cast<size_t>(trigger)];
        QVERIFY2(
            std::abs(after - slowPixelsPerFrame) < 1.2,
            qPrintable(QStringLiteral("first fast frame must keep the slow speed: %1 expected %2")
                           .arg(after)
                           .arg(slowPixelsPerFrame)));

        // The animation is driven by playback time, and playback has slowed
        // enough here that the first Hermite frames are close to the steady
        // drift. Check the speed across the whole fast phase peaks far above it.
        const double maxFastVelocity = [&] {
            double maximum = 0.0;
            for (int frame = trigger + 1; frame < run.finishFrame; ++frame)
                maximum = std::max(maximum, std::abs(run.offsets[frame + 1] - run.offsets[frame]));
            return maximum;
        }();
        QVERIFY2(maxFastVelocity > slowPixelsPerFrame * 8.0,
                 "the fast phase must move much faster than the steady drift");

        const double finishStep = run.offsets[static_cast<size_t>(run.finishFrame)] -
                                  run.offsets[static_cast<size_t>(run.finishFrame - 1)];
        const double resumeStep = run.offsets[static_cast<size_t>(run.finishFrame + 1)] -
                                  run.offsets[static_cast<size_t>(run.finishFrame)];
        QVERIFY2(std::abs(finishStep - slowPixelsPerFrame) < 1.2 &&
                     std::abs(resumeStep - slowPixelsPerFrame) < 1.2,
                 qPrintable(QStringLiteral(
                                "fast motion must settle into the slow speed: %1/%2 expected %3")
                                .arg(finishStep)
                                .arg(resumeStep)
                                .arg(slowPixelsPerFrame)));

        const double landedFraction = (run.finishTick - run.finishStartTick) / width;
        QVERIFY2(
            std::abs(landedFraction - 0.2) < 0.002,
            qPrintable(
                QStringLiteral("the playhead must settle at 20 percent: %1").arg(landedFraction)));

        const double triggerTick = static_cast<double>(trigger) * run.ticksPerFrame;
        const int triggerOffsetIndex = trigger;
        const double triggerFraction =
            (triggerTick - run.offsets[triggerOffsetIndex] / 1000.0 * width) / width;
        QVERIFY2(
            triggerFraction >= ratio / 100.0 - 0.006 && triggerFraction <= ratio / 100.0 + 0.01,
            qPrintable(
                QStringLiteral("flip trigger at %1 for ratio %2").arg(triggerFraction).arg(ratio)));
    }
}

void EditorInteractionTests::autoPageTurnFlipSettlesAtLeftEdge() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::Flip, 100);
    run.run(240);
    QVERIFY2(run.triggerFrame > 0, "the plain flip must trigger");
    QVERIFY2(run.finishFrame > run.triggerFrame, "the plain flip must animate");
    QVERIFY2(run.finishFrame < 240, "the plain flip must settle");
    const double beforeTrigger = run.offsets[static_cast<size_t>(run.triggerFrame)];
    QVERIFY2(beforeTrigger < 1.0, "plain flip must not drift before its trigger");

    const double landedFraction = (run.finishTick - run.finishStartTick) / run.widthTicks();
    QVERIFY2(
        std::abs(landedFraction) < 0.002,
        qPrintable(
            QStringLiteral("plain flip must settle at the left edge: %1").arg(landedFraction)));

    const double settledOffset = run.viewport.horizontalOffset();
    run.animator.onPlaybackPosition(run.tick + run.ticksPerFrame * 4.0, true);
    QCOMPARE(run.viewport.horizontalOffset(), settledOffset);
}

void EditorInteractionTests::autoPageTurnPreferenceChangeKeepsActiveFlipOnCourse() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    while (run.triggerFrame < 0 && run.frameCount < 420)
        run.run(1);
    QVERIFY2(run.triggerFrame > 0, "the page turn must trigger");
    run.run(5);
    QVERIFY2(run.animator.isFastFlipping(), "the first flip should still be in flight");

    // Adjusting the preference during a turn must not strand the viewport
    // between the start and the previous landing anchor.
    run.animator.setRatioPercent(80);
    run.animator.setMode(AppOptionsGlobal::AutoPageTurnAnimation::Flip);
    QVERIFY2(run.animator.isFastFlipping(), "a preference change must not abort the active flip");

    const int framesBeforeFinish = run.frameCount;
    run.run(80);
    QVERIFY2(run.finishFrame > framesBeforeFinish, "the active flip must finish after the change");
    const double landedFraction = (run.finishTick - run.finishStartTick) / run.widthTicks();
    QVERIFY2(std::abs(landedFraction - AutoPageTurnUtils::flipLandingFraction) < 0.002,
             qPrintable(QStringLiteral("the in-flight flip must keep its landing anchor: %1")
                            .arg(landedFraction)));

    // The new plain-flip preference applies after that turn: no slow drift.
    const double settledOffset = run.viewport.horizontalOffset();
    run.run(30);
    QCOMPARE(run.viewport.horizontalOffset(), settledOffset);
}

void EditorInteractionTests::autoPageTurnRatioChangeAppliesToTheNextTurn() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    while (run.triggerFrame < 0 && run.frameCount < 420)
        run.run(1);
    QVERIFY(run.triggerFrame > 0);
    run.run(5);
    run.animator.setRatioPercent(80);
    QVERIFY(run.animator.isFastFlipping());

    run.run(80);
    QVERIFY2(run.finishFrame > 0, "the first flip must finish");
    const double firstLanding = (run.finishTick - run.finishStartTick) / run.widthTicks();
    QVERIFY2(std::abs(firstLanding - AutoPageTurnUtils::flipLandingFraction) < 0.002,
             qPrintable(QStringLiteral("the first landing anchor changed: %1").arg(firstLanding)));

    while (!run.animator.isFastFlipping() && run.frameCount < 1200)
        run.run(1);
    QVERIFY2(run.animator.isFastFlipping(), "the next page turn must trigger at the new ratio");
    const double triggerFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(std::abs(triggerFraction - 0.80) < 0.012,
             qPrintable(
                 QStringLiteral("the next turn should start near 80%%: %1").arg(triggerFraction)));
}

void EditorInteractionTests::autoPageTurnSlowDriftAdvancesSubpixelBySubpixel() {
    constexpr double pageSeconds = 14.0;
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100, pageSeconds);
    const double slowPixelsPerFrame = AutoPageTurnUtils::slowScrollFraction *
                                      run.viewport.viewportSize().width() * frameSeconds /
                                      pageSeconds;
    QVERIFY2(slowPixelsPerFrame < 0.5, "the drift must need subpixel offsets to stay smooth");

    run.run(300);
    const double expectedDrift = slowPixelsPerFrame * run.frameCount;
    QVERIFY2(std::abs(run.viewport.horizontalOffset() - expectedDrift) < 1.0,
             qPrintable(QStringLiteral("subpixel drift lost progress: %1 expected %2")
                            .arg(run.viewport.horizontalOffset())
                            .arg(expectedDrift)));

    run.run(1100);
    QVERIFY2(run.triggerFrame > 0 && run.finishFrame > run.triggerFrame,
             "the slow drift must still reach and complete a page turn");
    const double landedFraction = (run.finishTick - run.finishStartTick) / run.widthTicks();
    QVERIFY2(
        std::abs(landedFraction - 0.2) < 0.0005,
        qPrintable(QStringLiteral("subpixel landing missed 20 percent: %1").arg(landedFraction)));

    const double offsetAtFinish = run.viewport.horizontalOffset();
    const int resumeFrames = 30;
    run.run(resumeFrames);
    const double resumedDrift = run.viewport.horizontalOffset() - offsetAtFinish;
    QVERIFY2(
        std::abs(resumedDrift - slowPixelsPerFrame * resumeFrames) < 1.0,
        qPrintable(QStringLiteral("slow drift did not resume in subpixel steps: %1 expected %2")
                       .arg(resumedDrift)
                       .arg(slowPixelsPerFrame * resumeFrames)));
}

void EditorInteractionTests::autoPageTurnIgnoresSmallBackwardTickJitter() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 90);
    while (run.triggerFrame < 0 && run.frameCount < 420)
        run.run(1);
    QVERIFY2(run.triggerFrame > 0, "the page turn must trigger at 90 percent");
    run.run(8);
    QVERIFY(run.animator.isFastFlipping());

    // A delayed frame followed by the playback clock reporting a tick slightly
    // before the previous one is timer jitter, not a seek. Interrupting the
    // turn there would strand the playhead around the middle of the page.
    run.feed(run.tick + run.ticksPerFrame * 12.0, run.nowNs + frameNs * 12);
    run.feed(run.tick - 2.5, run.nowNs + frameNs);
    QVERIFY2(run.animator.isFastFlipping(),
             "small backward tick jitter must not abort the active flip");

    for (int i = 0; i < 80 && run.animator.isFastFlipping(); ++i)
        run.feed(run.tick + run.ticksPerFrame, run.nowNs + frameNs);
    QVERIFY2(!run.animator.isFastFlipping(), "the flip must settle after the jitter");
    const double landedFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(
        std::abs(landedFraction - AutoPageTurnUtils::flipLandingFraction) < 0.0005,
        qPrintable(
            QStringLiteral("jitter must not change the landing anchor: %1").arg(landedFraction)));
}

void EditorInteractionTests::autoPageTurnUserScrollDuringSlowDriftTakesOwnership() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    run.run(30);
    const double slowPixelsPerFrame = AutoPageTurnUtils::slowScrollFraction * run.ticksPerFrame /
                                      run.widthTicks() * run.viewport.viewportSize().width();
    QVERIFY(!run.animator.isFastFlipping());

    run.viewport.scrollBy({80.0, 0.0});
    const double userOffset = run.viewport.horizontalOffset();
    QVERIFY(userOffset > 80.0);

    // A held gesture keeps ownership even on playback frames that produce no
    // new viewport write. The animator must not drift underneath the fingers.
    for (int i = 0; i < 12; ++i) {
        run.step(true);
        QVERIFY2(!run.animator.isFastFlipping(), "manual panning must not trigger a fast flip");
        QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    }

    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    run.run(cooldownFrames - 1);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    QVERIFY(!run.animator.isFastFlipping());
    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    run.step(false);
    const double resumedDrift = run.viewport.horizontalOffset() - userOffset;
    QVERIFY2(std::abs(resumedDrift - slowPixelsPerFrame) < 0.05,
             qPrintable(QStringLiteral("drift must resume from the user viewport: %1 expected %2")
                            .arg(resumedDrift)
                            .arg(slowPixelsPerFrame)));
}

void EditorInteractionTests::autoPageTurnUserScrollDuringFastFlipYields() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 90);
    while (run.triggerFrame < 0 && run.frameCount < 420)
        run.run(1);
    QVERIFY2(run.triggerFrame > 0, "the page turn must trigger at 90 percent");
    run.run(5);
    QVERIFY(run.animator.isFastFlipping());

    run.viewport.scrollBy({120.0, 0.0});
    const double userOffset = run.viewport.horizontalOffset();
    run.step(true);
    QVERIFY2(!run.animator.isFastFlipping(), "manual scrolling must cancel the stale flip path");
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);

    for (int i = 0; i < 8; ++i) {
        run.step(true);
        QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    }
    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    run.run(cooldownFrames - 1);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    QVERIFY(!run.animator.isFastFlipping());

    // Playback ran on during the cooldown, so the playhead is now well beyond
    // the right edge. Following resumes anyway with a fresh, longer return.
    for (int i = 0; i < 20 && !run.animator.isFastFlipping(); ++i)
        run.step(false);
    QVERIFY2(run.animator.isFastFlipping(),
             "playback outside the viewport must be recovered after the cooldown");
    const int recoveryStartFrame = run.frameCount;
    for (int i = 0; i < 240 && run.animator.isFastFlipping(); ++i)
        run.step(false);
    QVERIFY(!run.animator.isFastFlipping());
    QVERIFY2(run.frameCount - recoveryStartFrame > 36,
             "a multi-page recovery must not keep the 600 ms single-page duration");
    const double landedFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(
        std::abs(landedFraction - 0.2) < 0.002,
        qPrintable(
            QStringLiteral("the recovered page must land at 20 percent: %1").arg(landedFraction)));
}

void EditorInteractionTests::autoPageTurnZoomDuringFastFlipInvalidatesTrajectory() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    while (run.triggerFrame < 0 && run.frameCount < 420)
        run.run(1);
    QVERIFY2(run.triggerFrame > 0, "the page turn must trigger");
    run.run(5);
    QVERIFY(run.animator.isFastFlipping());

    const double oldScale = run.viewport.horizontalScale();
    const double oldOffset = run.viewport.horizontalOffset();
    const double oldWidth = run.widthTicks();
    const quint64 revisionBeforeZoom = run.viewport.horizontalRevision();
    const double verticalScale = run.viewport.verticalScale();
    QVERIFY(run.viewport.setScale(
        oldScale * 0.8, verticalScale,
        {run.viewport.viewportSize().width() * 0.5, run.viewport.viewportSize().height() * 0.5}));
    QVERIFY(run.viewport.horizontalRevision() != revisionBeforeZoom);
    QVERIFY(run.widthTicks() > oldWidth);

    // Return the horizontal offset to its old value. An offset-only conflict
    // check can miss this zoom, while the horizontal width has changed.
    run.viewport.setOffset({std::round(oldOffset), run.viewport.verticalOffset()});
    QVERIFY(std::abs(run.viewport.horizontalOffset() - oldOffset) <= 0.5);
    const double zoomedOffset = run.viewport.horizontalOffset();
    const double newWidth = run.widthTicks();

    run.step(true);
    QVERIFY2(!run.animator.isFastFlipping(), "zoom must invalidate the cached flip geometry");
    QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
    for (int i = 0; i < 10; ++i) {
        run.step(true);
        QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
    }
    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
    run.run(cooldownFrames - 1);
    QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
    QVERIFY(!run.animator.isFastFlipping());

    bool freshFlip = false;
    for (int i = 0; i < 400 && !freshFlip; ++i) {
        run.step(false);
        freshFlip = run.animator.isFastFlipping();
    }
    QVERIFY2(freshFlip, "automatic turning must resume after zoom settles");
    QVERIFY2(std::abs(run.widthTicks() - newWidth) < 0.001,
             "the fresh flip must use the zoomed viewport width");
    for (int i = 0; i < 80 && run.animator.isFastFlipping(); ++i)
        run.step(false);
    QVERIFY(!run.animator.isFastFlipping());
    const double landedFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(std::abs(landedFraction - 0.2) < 0.002,
             qPrintable(
                 QStringLiteral("the fresh flip must land at 20 percent: %1").arg(landedFraction)));
}

void EditorInteractionTests::autoPageTurnZoomDuringSlowDriftRebasesToNewWidth() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    run.run(30);
    QVERIFY(!run.animator.isFastFlipping());
    const double oldWidth = run.widthTicks();
    const quint64 revisionBeforeZoom = run.viewport.horizontalRevision();
    QVERIFY(run.viewport.setScale(
        run.viewport.horizontalScale() * 0.8, run.viewport.verticalScale(),
        {run.viewport.viewportSize().width() * 0.5, run.viewport.viewportSize().height() * 0.5}));
    QVERIFY(run.viewport.horizontalRevision() != revisionBeforeZoom);
    QVERIFY(run.widthTicks() > oldWidth);
    const double newWidth = run.widthTicks();
    const double zoomedOffset = run.viewport.horizontalOffset();
    const double zoomedSlowPixelsPerFrame = AutoPageTurnUtils::slowScrollFraction *
                                            run.ticksPerFrame / newWidth *
                                            run.viewport.viewportSize().width();

    for (int i = 0; i < 12; ++i) {
        run.step(true);
        QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
        QVERIFY(!run.animator.isFastFlipping());
    }
    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
    run.run(cooldownFrames - 1);
    QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
    QVERIFY(!run.animator.isFastFlipping());
    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), zoomedOffset);
    run.step(false);
    const double resumedDrift = run.viewport.horizontalOffset() - zoomedOffset;
    QVERIFY2(std::abs(resumedDrift - zoomedSlowPixelsPerFrame) < 0.05,
             qPrintable(QStringLiteral("drift after zoom: %1 expected %2")
                            .arg(resumedDrift)
                            .arg(zoomedSlowPixelsPerFrame)));

    bool freshFlip = false;
    for (int i = 0; i < 500 && !freshFlip; ++i) {
        run.step(false);
        freshFlip = run.animator.isFastFlipping();
    }
    QVERIFY2(freshFlip, "the page turn must trigger again at the new zoom");
    QVERIFY(std::abs(run.widthTicks() - newWidth) < 0.001);
    for (int i = 0; i < 80 && run.animator.isFastFlipping(); ++i)
        run.step(false);
    QVERIFY(!run.animator.isFastFlipping());
    const double landedFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(
        std::abs(landedFraction - 0.2) < 0.002,
        qPrintable(
            QStringLiteral("the zoomed page must land at 20 percent: %1").arg(landedFraction)));
}

void EditorInteractionTests::autoPageTurnOffscreenRecoversAfterCooldown() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    run.run(30);
    run.viewport.scrollBy({1000.0, 0.0});
    const double awayOffset = run.viewport.horizontalOffset();
    run.step(true);
    QCOMPARE(run.viewport.horizontalOffset(), awayOffset);
    run.step(false);
    QVERIFY(!run.animator.isFastFlipping());

    // The user leaves the playhead off-screen and never adjusts the viewport
    // again. Nothing writes during the two-second cooldown.
    run.run(cooldownFrames - 1);
    QCOMPARE(run.viewport.horizontalOffset(), awayOffset);
    QVERIFY(!run.animator.isFastFlipping());
    run.step(false);
    QCOMPARE(run.viewport.horizontalOffset(), awayOffset);
    QVERIFY(!run.animator.isFastFlipping());

    // At expiry the playhead is still outside the viewport. Automatic
    // following resumes anyway by returning to the current playback position.
    bool recovering = false;
    for (int i = 0; i < 20 && !recovering; ++i) {
        run.step(false);
        recovering = run.animator.isFastFlipping();
    }
    QVERIFY2(recovering, "an off-screen playhead must be recovered without manual scrolling");
    for (int i = 0; i < 80 && run.animator.isFastFlipping(); ++i)
        run.step(false);
    QVERIFY(!run.animator.isFastFlipping());
    const double landedFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(
        std::abs(landedFraction - 0.2) < 0.002,
        qPrintable(
            QStringLiteral("the returned page must land at 20 percent: %1").arg(landedFraction)));
}

void EditorInteractionTests::autoPageTurnUserScrollWhilePausedStaysManual() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    run.run(30);
    run.viewport.scrollBy({80.0, 0.0});
    const double userOffset = run.viewport.horizontalOffset();

    run.animator.onPlaybackPosition(run.tick, false, false, true);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    for (int i = 0; i < 8; ++i) {
        run.animator.onPlaybackPosition(run.tick, false);
        QCOMPARE(run.viewport.horizontalOffset(), userOffset);
        QVERIFY(!run.animator.isFastFlipping());
    }

    const double slowPixelsPerFrame = AutoPageTurnUtils::slowScrollFraction * run.ticksPerFrame /
                                      run.widthTicks() * run.viewport.viewportSize().width();
    // Wall-clock time passes while playback is paused. Reaching the deadline
    // must not write the viewport until playback resumes.
    run.nowNs += cooldownNs + frameNs;
    run.animator.onPlaybackPosition(run.tick, false);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    run.feed(run.tick + run.ticksPerFrame, run.nowNs + frameNs);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    run.feed(run.tick + run.ticksPerFrame, run.nowNs + frameNs);
    const double resumedDrift = run.viewport.horizontalOffset() - userOffset;
    QVERIFY2(std::abs(resumedDrift - slowPixelsPerFrame) < 0.05,
             qPrintable(
                 QStringLiteral("drift must resume once playback restarts: %1").arg(resumedDrift)));
}

void EditorInteractionTests::autoPageTurnVerticalNavigationDoesNotInterrupt() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    run.run(30);
    const double slowPixelsPerFrame = AutoPageTurnUtils::slowScrollFraction * run.ticksPerFrame /
                                      run.widthTicks() * run.viewport.viewportSize().width();
    const quint64 revisionBefore = run.viewport.horizontalRevision();
    const double offsetBefore = run.viewport.horizontalOffset();

    run.viewport.scrollBy({0.0, 30.0});
    QVERIFY(run.viewport.setScale(
        run.viewport.horizontalScale(), run.viewport.verticalScale() * 1.1,
        {run.viewport.viewportSize().width() * 0.5, run.viewport.viewportSize().height() * 0.5}));
    QCOMPARE(run.viewport.horizontalRevision(), revisionBefore);
    QCOMPARE(run.viewport.horizontalOffset(), offsetBefore);

    run.run(20);
    const double drifted = run.viewport.horizontalOffset() - offsetBefore;
    QVERIFY2(
        std::abs(drifted - 20.0 * slowPixelsPerFrame) < 0.05,
        qPrintable(QStringLiteral("vertical navigation paused horizontal drift: %1 expected %2")
                       .arg(drifted)
                       .arg(20.0 * slowPixelsPerFrame)));

    bool flipping = false;
    for (int i = 0; i < 500 && !flipping; ++i) {
        run.step(false);
        flipping = run.animator.isFastFlipping();
    }
    QVERIFY2(flipping, "horizontal turning must still reach its trigger");
    run.run(8);
    QVERIFY(run.animator.isFastFlipping());
    const quint64 revisionDuringFlip = run.viewport.horizontalRevision();
    const double midFlipOffset = run.viewport.horizontalOffset();
    run.viewport.scrollBy({0.0, -20.0});
    QVERIFY(run.viewport.setScale(
        run.viewport.horizontalScale(), run.viewport.verticalScale() * 0.9,
        {run.viewport.viewportSize().width() * 0.5, run.viewport.viewportSize().height() * 0.5}));
    QCOMPARE(run.viewport.horizontalRevision(), revisionDuringFlip);
    QCOMPARE(run.viewport.horizontalOffset(), midFlipOffset);
    run.run(4);
    QVERIFY2(run.animator.isFastFlipping(),
             "vertical navigation must not cancel or restart the active flip");

    for (int i = 0; i < 80 && run.animator.isFastFlipping(); ++i)
        run.step(false);
    QVERIFY(!run.animator.isFastFlipping());
    const double landedFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(std::abs(landedFraction - 0.2) < 0.002,
             qPrintable(QStringLiteral("vertical navigation changed the landing anchor: %1")
                            .arg(landedFraction)));
}

void EditorInteractionTests::autoPageTurnInstantPagesWithoutUserCooldown() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::Instant, 100);
    const quint64 revisionBefore = run.viewport.horizontalRevision();
    bool firstPage = false;
    for (int i = 0; i < 240 && !firstPage; ++i) {
        run.step(false);
        firstPage = run.viewport.horizontalOffset() > 0.0;
    }
    QVERIFY2(firstPage, "instant mode must hard cut at the page threshold");
    QCOMPARE(run.viewport.horizontalRevision(), revisionBefore);
    QVERIFY(!run.animator.isFastFlipping());

    const double firstOffset = run.viewport.horizontalOffset();
    int framesToSecondPage = 0;
    while (run.viewport.horizontalOffset() == firstOffset && framesToSecondPage < 400) {
        run.step(false);
        ++framesToSecondPage;
    }
    QVERIFY2(run.viewport.horizontalOffset() != firstOffset,
             "instant mode must reach the next page");
    QVERIFY2(framesToSecondPage < 220,
             qPrintable(QStringLiteral("instant pages waited for a user cooldown: %1 frames")
                            .arg(framesToSecondPage)));
    QCOMPARE(run.viewport.horizontalRevision(), revisionBefore);
}

void EditorInteractionTests::autoPageTurnReactivationPreservesPageBeforeTrigger() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::Instant, 90);
    run.run(30);
    run.animator.setActive(false);

    // Editing can move the viewport while the animator is inactive. If the
    // playhead is still before the trigger, ending the edit must keep that view.
    run.viewport.scrollBy({120.0, 0.0});
    const double userOffset = run.viewport.horizontalOffset();
    run.run(20);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);

    run.animator.setActive(true);
    run.step(false);
    QVERIFY(!run.animator.isFastFlipping());
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    run.run(30);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);

    // Reactivating after the trigger has already been crossed still aligns the
    // page immediately in Instant mode.
    run.animator.setActive(false);
    run.run(200);
    QCOMPARE(run.viewport.horizontalOffset(), userOffset);
    run.animator.setActive(true);
    run.step(false);
    QVERIFY(run.viewport.horizontalOffset() != userOffset);
    QVERIFY(!run.animator.isFastFlipping());
}

void EditorInteractionTests::autoPageTurnFastFlipFreezesWhilePaused() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    while (run.triggerFrame < 0 && run.frameCount < 420)
        run.run(1);
    QVERIFY(run.triggerFrame > 0);
    run.run(8);
    QVERIFY(run.animator.isFastFlipping());

    const double pausedTick = run.tick;
    const qint64 pausedAt = run.nowNs + frameNs;
    run.nowNs = pausedAt;
    run.animator.onPlaybackPosition(pausedTick, false);
    QVERIFY2(run.animator.isFastFlipping(), "pausing must freeze an in-flight flip");
    const double frozenOffset = run.viewport.horizontalOffset();

    // Wall time passes well beyond the remaining animation duration while
    // playback is paused. The frozen visual position must not advance.
    for (int i = 1; i <= 60; ++i) {
        run.nowNs = pausedAt + static_cast<qint64>(i) * frameNs;
        run.animator.onPlaybackPosition(pausedTick, false);
        QVERIFY(run.animator.isFastFlipping());
        QCOMPARE(run.viewport.horizontalOffset(), frozenOffset);
    }

    run.nowNs = pausedAt + 61 * frameNs;
    run.tick = pausedTick + run.ticksPerFrame;
    run.animator.onPlaybackPosition(run.tick, true);
    QVERIFY2(run.animator.isFastFlipping(),
             "the first frame after resume must continue from the frozen progress");
    QVERIFY(std::abs(run.viewport.horizontalOffset() - frozenOffset) <
            run.viewport.viewportSize().width() * 0.1);

    for (int i = 0; i < 80 && run.animator.isFastFlipping(); ++i)
        run.feed(run.tick + run.ticksPerFrame, run.nowNs + frameNs);
    QVERIFY(!run.animator.isFastFlipping());
    const double landedFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(std::abs(landedFraction - 0.2) < 0.002,
             qPrintable(QStringLiteral("the resumed flip must still land at 20 percent: %1")
                            .arg(landedFraction)));
}

void EditorInteractionTests::autoPageTurnPausedSeekCancelsFrozenFlip() {
    for (const bool returnToStart : {false, true}) {
        PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
        while (run.triggerFrame < 0 && run.frameCount < 420)
            run.run(1);
        QVERIFY(run.triggerFrame > 0);
        run.run(8);
        QVERIFY(run.animator.isFastFlipping());

        const qint64 pausedAt = run.nowNs + frameNs;
        run.nowNs = pausedAt;
        run.animator.onPlaybackPosition(run.tick, false);
        QVERIFY(run.animator.isFastFlipping());
        const double frozenOffset = run.viewport.horizontalOffset();

        run.nowNs += frameNs;
        run.tick = returnToStart ? 0.0 : run.viewport.endTick() + run.widthTicks() * 2.0;
        const double seekTick = run.tick;
        run.animator.onPlaybackPosition(seekTick, false);
        QVERIFY2(!run.animator.isFastFlipping(),
                 "a paused seek must discard the frozen flip trajectory");
        QVERIFY(run.viewport.horizontalOffset() != frozenOffset);

        const double q = (seekTick - run.viewport.startTick()) / run.widthTicks();
        QVERIFY2(q >= -1e-9 && q <= 1.0 + 1e-9,
                 qPrintable(
                     QStringLiteral("automatic alignment must keep the sought playhead visible: %1")
                         .arg(q)));
    }
}

void EditorInteractionTests::autoPageTurnFastFlipFreezesWhileBuffering() {
    PageAnimationRun run(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll, 100);
    while (run.triggerFrame < 0 && run.frameCount < 420)
        run.run(1);
    QVERIFY(run.triggerFrame > 0);
    run.run(8);
    QVERIFY(run.animator.isFastFlipping());

    // Buffering, like pause, reports a non-advancing playback position when it
    // starts and then stops delivering updates until the engine is ready.
    const double frozenTick = run.tick;
    run.nowNs += frameNs;
    run.animator.onPlaybackPosition(frozenTick, false);
    QVERIFY(run.animator.isFastFlipping());
    const double frozenOffset = run.viewport.horizontalOffset();

    const qint64 bufferingEnds = run.nowNs + 60 * frameNs;
    run.nowNs = bufferingEnds + frameNs;
    run.tick = frozenTick + run.ticksPerFrame;
    run.animator.onPlaybackPosition(run.tick, true);
    QVERIFY2(run.animator.isFastFlipping(),
             "buffering time must not consume the remaining page-turn animation");
    QVERIFY(std::abs(run.viewport.horizontalOffset() - frozenOffset) <
            run.viewport.viewportSize().width() * 0.1);

    for (int i = 0; i < 80 && run.animator.isFastFlipping(); ++i)
        run.feed(run.tick + run.ticksPerFrame, run.nowNs + frameNs);
    QVERIFY(!run.animator.isFastFlipping());
    const double landedFraction = (run.tick - run.viewport.startTick()) / run.widthTicks();
    QVERIFY2(std::abs(landedFraction - 0.2) < 0.002,
             qPrintable(QStringLiteral("the buffering-resumed flip must land at 20 percent: %1")
                            .arg(landedFraction)));
}
