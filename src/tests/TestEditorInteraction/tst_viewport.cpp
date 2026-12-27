#include "tst_editor_interaction.h"
#include "../TestSupport/GuiAppFixture.h"

#include "AppContext.h"
#include "UI/Views/Common/EditorFocus.h"
#include "UI/Views/Common/EditorViewportAnimation.h"
#include "UI/Views/Common/EditorViewportController.h"
#include "UI/Views/Common/EditorWheelController.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"

#include <QQuickItem>
#include <QWheelEvent>
#include <QtTest/QTest>

#include <cmath>

void EditorInteractionTests::viewportMargin() {
    EditorViewportController marginViewport;
    marginViewport.setContentTickRange(0, 20000);
    marginViewport.setLeftMarginPx(10);
    marginViewport.setContentTickRange(0, 20000);
    marginViewport.setViewportSize(QSizeF(800, 300));
    QVERIFY2((qFuzzyIsNull(marginViewport.horizontalOffset()) &&
              qFuzzyCompare(marginViewport.tickToSceneX(0), 10.0) &&
              qFuzzyCompare(marginViewport.startTick(), -75.0)),
             "the initial viewport must show the margin before tick zero");
}

void EditorInteractionTests::emptyContentKeepsViewportZoomUsable_data() {
    QTest::addColumn<int>("leftMargin");
    QTest::newRow("empty-content") << 0;
    QTest::newRow("empty-content-with-playhead-margin") << 10;
}

void EditorInteractionTests::emptyContentKeepsViewportZoomUsable() {
    QFETCH(int, leftMargin);
    EditorViewportController viewport;
    viewport.setScaleBounds(0.0001, 5, 0.5, 8);
    viewport.setContentTickRange(0, 37500);
    viewport.setVerticalContent(2500, 1);
    viewport.setViewportSize({900, 450});
    viewport.setLeftMarginPx(leftMargin);
    QVERIFY(viewport.setScale(1, 1, {}));

    viewport.setContentTickRange(0, 0);
    QVERIFY(std::isfinite(viewport.horizontalScale()));
    QVERIFY(viewport.horizontalScale() > 0 && viewport.horizontalScale() <= 5);
    QCOMPARE(viewport.tickToSceneX(0), double(leftMargin));

    viewport.setContentTickRange(0, 37500);
    QVERIFY(viewport.setScale(1.5, 1, {}));
    QCOMPARE(viewport.horizontalScale(), 1.5);
    QVERIFY(std::isfinite(viewport.startTick()) && std::isfinite(viewport.endTick()));
    QVERIFY(viewport.endTick() > viewport.startTick());
}

void EditorInteractionTests::viewportResizeClamping() {
    EditorViewportController viewport;
    viewport.setEnsureContentFillsViewport(false, false);
    viewport.setContentTickRange(0, 20000);
    viewport.setVerticalContent(20, 72);
    viewport.setViewportSize(QSizeF(800, 300));
    viewport.scrollBy(QPointF(300.25, 400.25));
    viewport.setViewportSize(QSizeF(1000, 500));
    QVERIFY2((qFuzzyCompare(viewport.horizontalOffset(), 300.0) &&
              qFuzzyCompare(viewport.verticalOffset(), 400.0)),
             "viewport offsets must align with integer scroll bar coordinates");

    viewport.scrollBy(QPointF(100000, 100000));
    viewport.setViewportSize(QSizeF(1900, 1300));
    QVERIFY2((qFuzzyCompare(viewport.horizontalOffset(), 767.0) &&
              qFuzzyCompare(viewport.verticalOffset(), 140.0)),
             "resizing must clamp preserved offsets to the new scroll range");
}

void EditorInteractionTests::pianoViewportZoomAnchor() {
    EditorViewportController pianoViewport;
    pianoViewport.setPixelsPerQuarterNote(64.0);
    pianoViewport.setScaleBounds(0.01, 5.0, 0.5, 8.0);
    pianoViewport.setEnsureContentFillsViewport(true, true);
    pianoViewport.setContentTickRange(0.0, 9600.0);
    pianoViewport.setVerticalContent(128.0, 12.0);
    pianoViewport.setViewportSize(QSizeF(800.0, 360.0));
    pianoViewport.setScale(1.25, 2.0, QPointF(400.0, 180.0));
    constexpr double targetKeyIndex = 60.0;
    const auto targetCenterUnit = PianoRollCoord::keyIndexToCenterY(targetKeyIndex, 1.0);
    pianoViewport.centerAt(4800.0, targetCenterUnit);
    const auto pianoCenter = pianoViewport.state();
    QVERIFY2((qFuzzyCompare(pianoCenter.centerTick, 4800.0) &&
              qFuzzyCompare(pianoCenter.centerUnit, 67.5) &&
              qFuzzyCompare(PianoRollCoord::centerYToKeyIndex(pianoCenter.centerUnit, 1.0),
                            targetKeyIndex)),
             "piano-roll key centers must round-trip through the viewport");
    pianoViewport.setScale(2.0, 3.0, QPointF(400.0, 180.0));
    const auto zoomedPianoCenter = pianoViewport.state();
    QVERIFY2((qFuzzyCompare(zoomedPianoCenter.centerTick, pianoCenter.centerTick) &&
              qFuzzyCompare(zoomedPianoCenter.centerUnit, pianoCenter.centerUnit)),
             "piano-roll zooming through the shared viewport must preserve its center anchor");
}

void EditorInteractionTests::wheelZoomKeepsPointerAnchored() {
    const auto animations = TestSupport::enableAnimationsForScope();
    QQuickItem surface;
    EditorViewportController viewport;
    viewport.setContentTickRange(480, 96000);
    viewport.setLeftMarginPx(10);
    viewport.setVerticalContent(128, 12);
    viewport.setViewportSize({831, 357});
    viewport.setOffsetPrecise({743.25, 416.75});
    EditorWheelController wheel(&viewport, nullptr, &surface);

    const QPointF pointer(273.375, 119.25);
    const auto scene = viewport.viewportToScene(pointer);
    const double tick = viewport.sceneXToTick(scene.x());
    const double unit = viewport.sceneYToUnit(scene.y());
    double peakError = 0;
    connect(&viewport, &EditorViewportController::viewportChanged, &surface, [&] {
        const QPointF projected(viewport.tickToSceneX(tick), viewport.unitToSceneY(unit));
        const auto error = projected - viewport.viewportToScene(pointer);
        peakError = std::max(peakError, error.manhattanLength());
    });
    for (const auto modifiers : {Qt::ControlModifier, Qt::AltModifier}) {
        const auto scale = [&] {
            return modifiers == Qt::ControlModifier ? viewport.horizontalScale()
                                                    : viewport.verticalScale();
        };
        for (const int delta : {120, -120}) {
            QWheelEvent event(pointer, pointer, {}, {0, delta}, Qt::NoButton, modifiers,
                              Qt::NoScrollPhase, false);
            QVERIFY(wheel.handleWheel(&event));
            const auto expected = delta < 0 ? 1.0 : (modifiers == Qt::ControlModifier ? 1.4 : 1.3);
            QTRY_COMPARE(scale(), expected);
            QVERIFY2(peakError < 1e-6, qPrintable(QString::number(peakError) + " px of drift"));
        }
    }
}

void EditorInteractionTests::directPanKeepsStateBoundedAndRebounds() {
    const auto animations = TestSupport::enableAnimationsForScope();
    EditorViewportController viewport;
    viewport.setContentTickRange(0, 96000);
    viewport.setVerticalContent(128, 12);
    viewport.setViewportSize({800, 300});
    const auto bottom = viewport.maximumOffset(Qt::Vertical);
    viewport.setOffset({0, bottom});
    const auto atEdge = viewport.state();
    viewport.panBy({-40, 40}, Qt::ScrollUpdate);
    const auto first = viewport.offset();
    QVERIFY(first.x() < 0 && first.x() > -40);
    QVERIFY(first.y() > bottom && first.y() < bottom + 40);
    QCOMPARE(viewport.viewportToScene({}), first);
    QCOMPARE(viewport.visibleSceneRect().topLeft(), first);
    QCOMPARE(viewport.logicalVisibleSceneRect().topLeft(), QPointF(0, bottom));
    QCOMPARE(viewport.state(), atEdge);

    viewport.panBy({-40, 40}, Qt::ScrollUpdate);
    const auto second = viewport.offset();
    QVERIFY(second.x() < first.x() && second.x() > 2 * first.x());
    QVERIFY(second.y() > first.y() && second.y() - first.y() < first.y() - bottom);
    viewport.panBy({80.25, -80.25}, Qt::ScrollUpdate);
    QCOMPARE(viewport.offset(), QPointF(0.25, bottom - 0.25));

    viewport.panBy({-1000, 1000}, Qt::ScrollUpdate);
    QVERIFY(viewport.offset().x() > -viewport.viewportSize().width());
    QVERIFY(viewport.offset().y() < bottom + viewport.viewportSize().height());
    viewport.panBy({}, Qt::ScrollEnd);
    QVERIFY(viewport.isOffsetAnimationRunning());
    QTRY_COMPARE(viewport.offset(), QPointF(0, bottom));
    QCOMPARE(viewport.state(), atEdge);

    viewport.panBy({-40, 20}, Qt::ScrollUpdate);
    viewport.panBy({}, Qt::ScrollEnd);
    viewport.setOffset({12, 20});
    QVERIFY(!viewport.isOffsetAnimationRunning());
    QCOMPARE(viewport.offset(), QPointF(12, 20));
    viewport.panBy({-20, 0}, Qt::ScrollUpdate);
    viewport.setViewportSize({700, 400});
    QCOMPARE(viewport.offset(), QPointF(0, 20));

    viewport.panBy({0, -60}, Qt::ScrollUpdate);
    viewport.panBy({}, Qt::ScrollEnd);
    viewport.setStartTickPrecise(1234.25);
    QVERIFY(viewport.verticalOffset() < 0);
    QTRY_COMPARE(viewport.verticalOffset(), 0.);
    QCOMPARE(viewport.startTick(), 1234.25);
}

void EditorInteractionTests::momentumStopsOnlyAtTheImpactedEdge() {
    EditorViewportController viewport;
    viewport.setContentTickRange(0, 96000);
    viewport.setVerticalContent(128, 12);
    viewport.setViewportSize({800, 300});
    viewport.panBy({4, 20}, Qt::ScrollBegin);
    const auto stopped = viewport.panBy({-30, 40}, Qt::ScrollMomentum);
    QVERIFY(stopped.testFlag(Qt::Horizontal));
    QVERIFY(!stopped.testFlag(Qt::Vertical));
    QTRY_COMPARE(viewport.horizontalOffset(), 0.0);
    viewport.panBy({-20, 30}, Qt::ScrollMomentum);
    QCOMPARE(viewport.offset(), QPointF(0, 90));
    viewport.panBy({}, Qt::ScrollEnd);
    viewport.panBy({-20, 0}, Qt::ScrollBegin);
    QVERIFY(viewport.horizontalOffset() < 0);
    viewport.stopAnimation();
    QCOMPARE(viewport.offset(), QPointF(0, 90));
}

void EditorInteractionTests::wheelOverscrollHonorsDeviceAndAxis() {
    QQuickItem surface;
    EditorViewportController viewport;
    viewport.setContentTickRange(0, 96000);
    viewport.setVerticalContent(128, 12);
    viewport.setViewportSize({800, 300});
    EditorWheelController wheel(&viewport, nullptr, &surface);
    const auto send = [&](const QPointingDevice *device, Qt::ScrollPhase phase,
                          Qt::KeyboardModifiers modifiers, int pixels) {
        QWheelEvent event({80, 80}, {80, 80}, {0, pixels}, {0, pixels * 2}, Qt::NoButton, modifiers,
                          phase, false, Qt::MouseEventNotSynthesized, device);
        QVERIFY(wheel.handleWheel(&event));
    };
    const QPointingDevice pad("pad", 1, QInputDevice::DeviceType::TouchPad,
                              QPointingDevice::PointerType::Finger,
                              QInputDevice::Capability::PixelScroll, 2, 0);
    const QPointingDevice pen("pen", 2, QInputDevice::DeviceType::Stylus,
                              QPointingDevice::PointerType::Pen,
                              QInputDevice::Capability::PixelScroll, 1, 1);
    send(&pad, Qt::ScrollBegin, Qt::ShiftModifier, 40);
    QVERIFY(viewport.horizontalOffset() < 0);
    QCOMPARE(viewport.verticalOffset(), 0.);
    send(&pad, Qt::ScrollEnd, Qt::NoModifier, 0);
    QTRY_COMPARE(viewport.offset(), QPointF());

    send(&pen, Qt::NoScrollPhase, Qt::NoModifier, 40);
    QVERIFY(viewport.verticalOffset() < 0);
    QTRY_COMPARE(viewport.offset(), QPointF());

    send(QPointingDevice::primaryPointingDevice(), Qt::NoScrollPhase, Qt::NoModifier, 60);
    QCOMPARE(viewport.offset(), QPointF());
    viewport.setVerticalContent(0, 1);
    send(&pad, Qt::ScrollUpdate, Qt::NoModifier, 40);
    QCOMPARE(viewport.offset(), QPointF());
}

void EditorInteractionTests::focusReveal() {
    EditorViewportController focusViewport;
    focusViewport.setEnsureContentFillsViewport(false, false);
    focusViewport.setContentTickRange(0, 30000);
    focusViewport.setVerticalContent(20, 72);
    focusViewport.setViewportSize(QSizeF(800, 300));
    focusViewport.scrollBy(QPointF(300, 400));
    int focusViewportChanges = 0;
    QObject::connect(&focusViewport, &EditorViewportController::viewportChanged, &focusViewport,
                     [&focusViewportChanges] { ++focusViewportChanges; });
    QVERIFY2((focusViewport.ensureVisible(QRectF(500, 500, 100, 50), 24, 24) &&
              qFuzzyCompare(focusViewport.horizontalOffset(), 300.0) &&
              qFuzzyCompare(focusViewport.verticalOffset(), 400.0) && focusViewportChanges == 0),
             "revealing an already visible focus must not move or notify the viewport");
    QVERIFY2((focusViewport.ensureVisible(QRectF(1050, 680, 100, 40), 24, 24) &&
              qFuzzyCompare(focusViewport.horizontalOffset(), 374.0) &&
              qFuzzyCompare(focusViewport.verticalOffset(), 444.0) && focusViewportChanges == 1),
             "revealing an obscured focus must scroll only the minimum required distance");
    QVERIFY2((focusViewport.ensureVisible(QRectF(320, 420, 10, 10), 24, 24) &&
              qFuzzyCompare(focusViewport.horizontalOffset(), 296.0) &&
              qFuzzyCompare(focusViewport.verticalOffset(), 396.0) && focusViewportChanges == 2),
             "revealing toward the leading edges must preserve the requested margin");
    QVERIFY2((focusViewport.ensureVisible(QRectF(1500, 900, 100, 40), 24, 24, true) &&
              focusViewport.logicalVisibleSceneRect().topLeft() == QPointF(824, 664)),
             "an animated focus reveal must publish its logical destination");
    QVERIFY2((focusViewport.ensureVisible(QRectF(1500, 900, 100, 40), 24, 24, false) &&
              qFuzzyCompare(focusViewport.horizontalOffset(), 824.0) &&
              qFuzzyCompare(focusViewport.verticalOffset(), 664.0)),
             "a non-animated focus reveal must reach the same destination");
    QVERIFY2((focusViewport.setOffset(QPointF(1200, 700), true) &&
              focusViewport.logicalVisibleSceneRect().topLeft() == QPointF(1200, 700)),
             "an animated direct viewport move must publish its logical destination");
    QVERIFY2((focusViewport.setOffset(QPointF(300, 400)) &&
              focusViewport.visibleSceneRect().topLeft() == QPointF(300, 400) &&
              focusViewport.logicalVisibleSceneRect().topLeft() == QPointF(300, 400)),
             "an immediate viewport move must replace a pending animated destination");
}

void EditorInteractionTests::nearestFocusPreservesZoomAndOverlappingAxes() {
    EditorViewportController viewport;
    viewport.setContentTickRange(0, 96000);
    viewport.setVerticalContent(128, 24);
    viewport.setViewportSize({800, 300});
    QVERIFY(viewport.setScale(2.0, 1.5, {}));
    QVERIFY(viewport.setOffsetPrecise({1500.25, 400.5}));
    const auto initial = viewport.visibleSceneRect();
    const auto mode = FocusRevealMode::Nearest;
    QList<QRectF> targets{{0, 500, 400, 36}, {2400, 300, 6000, 120}};
    const auto reveal = [&](bool animated) {
        return EditorFocus::reveal(viewport, mode, animated, [&] { return targets; });
    };

    // The viewport is in a gap. The long object on the right has the closest edge.
    QCOMPARE(EditorFocus::visibility(viewport, mode, targets),
             HistoryFocusVisibility::ScrollRequired);
    QVERIFY(reveal(true));
    const auto destination = viewport.logicalVisibleSceneRect();
    QCOMPARE(destination.intersected(targets.last()).width(), destination.width() / 5);
    QCOMPARE(destination.top(), initial.top());
    QCOMPARE(EditorFocus::visibility(viewport, mode, targets), HistoryFocusVisibility::Visible);
    QVERIFY(reveal(false));
    QCOMPARE(viewport.visibleSceneRect(), destination);

    // Neither axis alone suffices. Touching an edge has no visible area.
    targets = {{destination.left(), destination.bottom(), 200, 36},
               {0, destination.top(), 200, 36}};
    QCOMPARE(EditorFocus::visibility(viewport, mode, targets),
             HistoryFocusVisibility::ScrollRequired);
    QVERIFY(reveal(false));
    QCOMPARE(viewport.visibleSceneRect().left(), destination.left());
    QVERIFY(viewport.visibleSceneRect().contains(targets.first()));

    targets = {{0, 0, 1200, 360}};
    QVERIFY(reveal(false));
    const auto finalView = viewport.visibleSceneRect();
    QCOMPARE(finalView.intersected(targets.first()).size(), finalView.size() / 5);

    // The inset applies to a new reveal only. One pixel already in view is enough.
    targets = {{0, finalView.top(), finalView.left() + 1, 36}};
    QCOMPARE(EditorFocus::visibility(viewport, mode, targets), HistoryFocusVisibility::Visible);
    QVERIFY(reveal(false));
    QCOMPARE(viewport.visibleSceneRect(), finalView);
    QCOMPARE(viewport.horizontalScale(), 2.0);
    QCOMPARE(viewport.verticalScale(), 1.5);
}

void EditorInteractionTests::repeatedBoundaryScrollDoesNotNotify() {
    EditorViewportController boundedViewport;
    boundedViewport.setEnsureContentFillsViewport(false, false);
    boundedViewport.setContentTickRange(0, 100000);
    boundedViewport.setVerticalContent(2, 100);
    boundedViewport.setViewportSize(QSizeF(800, 300));
    int boundedViewportChanges = 0;
    QObject::connect(&boundedViewport, &EditorViewportController::viewportChanged, &boundedViewport,
                     [&boundedViewportChanges] { ++boundedViewportChanges; });
    boundedViewport.setStartTick(1000000);
    QVERIFY2((boundedViewportChanges == 1),
             "scrolling to the content boundary must notify the viewport once");
    boundedViewport.setStartTick(1000000);
    boundedViewport.scrollBy(QPointF(100, 100));
    QVERIFY2((boundedViewportChanges == 1),
             "repeated scrolling beyond a clamped boundary must not notify the viewport");
}

void EditorInteractionTests::animatedAndImmediateViewportDestinations() {
    const auto foreground = SingletonRegistry::current();
    AppContext second(*AppContext::s_self);
    const SingletonRegistry::Scope owner(second.services());
    SingletonRegistry::Context callbackContext;
    QPointF animatedOffset(10, 20);
    EditorViewportAnimation viewportAnimation([&](const QPointF &offset) {
        animatedOffset = offset;
        callbackContext = SingletonRegistry::current();
    });
    viewportAnimation.setAnimationEnabled(true);
    viewportAnimation.moveTo(animatedOffset, QPointF(100, 200), true);
    QVERIFY2((viewportAnimation.isRunning() &&
              viewportAnimation.logicalOffset(animatedOffset) == QPointF(100, 200)),
             "an animated viewport move must expose its logical destination immediately");
    {
        const SingletonRegistry::Scope other(foreground);
        callbackContext.reset();
        QTRY_VERIFY(animatedOffset != QPointF(10, 20) && callbackContext);
        QCOMPARE(callbackContext, second.services());
        QCOMPARE(SingletonRegistry::current(), foreground);
    }
    viewportAnimation.setAnimationEnabled(false);
    QCOMPARE(animatedOffset, QPointF(100, 200));
    QVERIFY(!viewportAnimation.isRunning());

    viewportAnimation.setAnimationEnabled(true);
    viewportAnimation.moveTo(animatedOffset, QPointF(10, 20), true);
    viewportAnimation.moveTo(animatedOffset, QPointF(100, 200), false);
    QVERIFY2((!viewportAnimation.isRunning() && animatedOffset == QPointF(100, 200)),
             "a non-animated viewport move must apply the same destination immediately");
}
