#include "tst_editor_interaction.h"

#include <QtTest/QTest>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/ComboBox.h>
#include <lite/GUI/Controls/OverlayScrollBar.h>
#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Controls/WheelInputController.h>

#include "UI/Views/Common/EditorScrollBars.h"
#include "UI/Views/Common/TimeGraphicsScene.h"

#include <QGraphicsRectItem>
#include <QGraphicsView>
#include <QScrollBar>
#include <QTextStream>
#include <QApplication>
#include <QWheelEvent>
#include <QWidget>
#include <QQuickWindow>
#include <QPointingDevice>
#include <QAccessible>
#include <QContextMenuEvent>
#include <QStyle>
#include <QDir>

#include <algorithm>

// Verify overlay metrics after deferred scene/range initialization.
namespace {

    int g_capturedWarningCount = 0;

    class WheelProbe final : public QWidget {
    public:
        int receivedWheelEvents = 0;

    protected:
        void wheelEvent(QWheelEvent *event) override {
            ++receivedWheelEvents;
            event->accept();
        }
    };

    bool sendWheelEvent(QWidget *target) {
        const QPointF position(target->rect().center());
        const QPointF globalPosition(target->mapToGlobal(position.toPoint()));
        QWheelEvent event(position, globalPosition, {}, QPoint(0, -120), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(target, &event);
        return event.isAccepted();
    }

    class SceneAwareScalableItem final : public QGraphicsRectItem, public IScalableItem {
    public:
        bool scaleInitializedInScene = false;
        bool visibleRectInitializedInScene = false;

    protected:
        void afterSetScale() override {
            scaleInitializedInScene = scene() != nullptr;
        }

        void afterSetVisibleRect() override {
            visibleRectInitializedInScene = scene() != nullptr;
        }
    };

    void configureScrollTarget(WheelInputController &controller, const Qt::Orientation orientation,
                               double &value, const double maximum, const double step) {
        controller.setScrollTarget(
            orientation,
            {
                .value = [&value] { return value; },
                .setValue = [&value](const double newValue) { value = newValue; },
                .boundedValue =
                    [maximum](const double newValue) { return std::clamp(newValue, 0.0, maximum); },
                .step = [step] { return step; },
                .canScroll = [] { return true; },
            });
    }
} // namespace

namespace {
    void flush() {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents();
    }
}

void EditorInteractionTests::sceneAttachment() {
    g_capturedWarningCount = 0;
    TimeGraphicsScene timeScene;
    SceneAwareScalableItem sceneAwareItem;
    timeScene.addCommonItem(&sceneAwareItem);
    QVERIFY2(
        (sceneAwareItem.scaleInitializedInScene && sceneAwareItem.visibleRectInitializedInScene),
        "scene-dependent item geometry must initialize after scene attachment");
    timeScene.removeCommonItem(&sceneAwareItem);
    const auto previousMessageHandler = qInstallMessageHandler(
        [](const QtMsgType type, const QMessageLogContext &, const QString &) {
            if (type == QtWarningMsg)
                ++g_capturedWarningCount;
        });
    timeScene.removeCommonItem(nullptr);
    qInstallMessageHandler(previousMessageHandler);
    QVERIFY2((g_capturedWarningCount == 0),
             "removing an absent optional graphics item must not emit a Qt warning");
}

void EditorInteractionTests::overlayStartupAndZoom() {
    QGraphicsView view;
    view.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *bar = OverlayScrollBar::install(&view, Qt::Horizontal);
    bar->setFixedHeight(16);
    QScrollBar *source = view.horizontalScrollBar();

    const auto flush = [] {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents();
    };

    // Scene ~2x the viewport, so the startup handle is ~50% and value is 0.
    const int sceneW = 1800, sceneH = 480;
    const int viewW = 900, viewH = 500;
    QGraphicsScene scene;
    scene.setSceneRect(0, 0, sceneW, sceneH);
    view.setScene(&scene);
    view.resize(viewW, viewH);
    view.show();
    flush();

    QVERIFY2((bar->maximum() > 0), "a scrolled view must show a range");
    QVERIFY2((bar->maximum() == source->maximum()), "bar range must mirror the view range");
    QVERIFY2((bar->pageStep() == source->pageStep()),
             "bar pageStep must copy the source after the recompute");
    QVERIFY2((bar->value() == source->value()), "bar value must follow the source");
    const double handleFraction =
        double(source->pageStep()) / (source->maximum() + source->pageStep());
    QVERIFY2((handleFraction > 0.4 && handleFraction < 0.6),
             "source handle length must be ~50% of the track, got " +
                 QString::number(handleFraction).toUtf8());

    // Subsequent zoom keeps the copy in sync, and the value follows Qt.
    view.scale(1.4, 1.4);
    flush();
    QVERIFY2((bar->maximum() == source->maximum()), "bar range must follow a zoom");
    QVERIFY2((bar->pageStep() == source->pageStep()), "bar pageStep must follow a zoom");
}

void EditorInteractionTests::rhiScrollbars() {
    const QDir imageDirectory(qEnvironmentVariable("LITE_SCROLLBAR_IMAGES"));
    const bool captureMenus = qEnvironmentVariableIsSet("LITE_SCROLLBAR_IMAGES");
    if (captureMenus) {
        QVERIFY(imageDirectory.mkpath("."));
        QVERIFY(ThemeManager::instance()->applyTheme(
            qEnvironmentVariable("DS_EDITOR_THEME", "lite-dark")));
    }
    QQuickWindow rhiViewport;
    rhiViewport.resize(900, 500);
    EditorScrollBars rhiBars(*rhiViewport.contentItem());
    QPointF requestedOffset(-1, -1);
    QObject::connect(&rhiBars, &EditorScrollBars::offsetChangeRequested, &rhiViewport,
                     [&requestedOffset](const QPointF &offset) { requestedOffset = offset; });
    rhiBars.setMetrics(QSizeF(1800, 1000), QPointF(0, 0), QSizeF(90, 50));
    rhiViewport.show();
    flush();

    auto *rhiHorizontal = rhiBars.horizontalBar();
    auto *rhiVertical = rhiBars.verticalBar();
    QVERIFY2((rhiHorizontal->maximum() == 900 && rhiHorizontal->pageStep() == 900),
             "RHI horizontal metrics must describe one visible page");
    QVERIFY2((rhiVertical->maximum() == 500 && rhiVertical->pageStep() == 500),
             "RHI vertical metrics must describe one visible page");
    QVERIFY2((rhiHorizontal->isVisible() && rhiVertical->isVisible()),
             "RHI bars with overflow must be visible");
    QVERIFY2((rhiHorizontal->width() == 884 && rhiVertical->height() == 484),
             "companion RHI bars must leave the bottom-right corner unobstructed");

    rhiHorizontal->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(&rhiViewport, Qt::Key_End);
    flush();
    QVERIFY2((requestedOffset == QPointF(900, 0)),
             "keyboard input on an RHI bar must request the corresponding camera offset");

    rhiBars.setMetrics({1800, 1000}, {0, 0}, {90, 50});
    const auto start = rhiHorizontal->mapToScene({12, 12}).toPoint();
    QTest::mousePress(&rhiViewport, Qt::LeftButton, {}, start);
    QTest::mouseMove(&rhiViewport, start + QPoint(320, -40));
    QTest::mouseRelease(&rhiViewport, Qt::LeftButton, {}, start + QPoint(320, -40));
    QVERIFY(requestedOffset.x() > 500 && requestedOffset.x() < 900);
    QCOMPARE(requestedOffset.y(), 0.0);

    auto *accessible = QAccessible::queryAccessibleInterface(rhiHorizontal);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::ScrollBar);
    QVERIFY(!accessible->text(QAccessible::Name).isEmpty());
    auto *values = accessible->valueInterface();
    QVERIFY(values);
    QCOMPARE(values->maximumValue().toInt(), 900);
    values->setCurrentValue(280);
    QCOMPARE(requestedOffset, QPointF(280, 0));

    auto *touchDevice = QTest::createTouchDevice();
    const QPoint verticalStart = rhiVertical->mapToScene({12, 12}).toPoint();
    auto touch = QTest::touchEvent(&rhiViewport, touchDevice);
    touch.press(0, verticalStart, &rhiViewport).commit();
    touch.move(0, verticalStart + QPoint(-50, 160), &rhiViewport).commit();
    touch.release(0, verticalStart + QPoint(-50, 160), &rhiViewport).commit();
    QCOMPARE(requestedOffset.x(), 280.0);
    QVERIFY(requestedOffset.y() > 250 && requestedOffset.y() < 450);

    const auto previousY = requestedOffset.y();
    const QPointF wheelPoint = rhiHorizontal->mapToScene({20, 10});
    QWheelEvent trackpad(wheelPoint, rhiViewport.mapToGlobal(wheelPoint), {0, -30}, {},
                         Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
    QCoreApplication::sendEvent(&rhiViewport, &trackpad);
    QCOMPARE(requestedOffset, QPointF(310, previousY));

    if (QApplication::style()->styleHint(QStyle::SH_ScrollBar_ContextMenu)) {
        QContextMenuEvent menuEvent(QContextMenuEvent::Mouse, start,
                                    rhiViewport.mapToGlobal(start));
        QCoreApplication::sendEvent(&rhiViewport, &menuEvent);
        auto *menu = rhiHorizontal->property("activeMenu").value<QObject *>();
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("opened").toBool());
        auto *menuContent = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(menuContent);
        QTRY_VERIFY(menuContent->window());
        QVERIFY(menuContent->width() >= QFontMetrics(QGuiApplication::font())
                                            .horizontalAdvance(QCoreApplication::translate(
                                                "OverlayScrollBar", "Scroll here")));
        if (captureMenus)
            QVERIFY(menuContent->window()->grabWindow().save(
                imageDirectory.filePath("menu-quick.png")));
        QTest::keyClick(menuContent->window(), Qt::Key_Down);
        QTRY_VERIFY(menu->property("currentIndex").toInt() >= 0);
        const int activeIndex = menu->property("currentIndex").toInt();
        if (captureMenus)
            QVERIFY(menuContent->window()->grabWindow().save(
                imageDirectory.filePath("menu-highlight-quick.png")));
        QTest::keyClick(menuContent->window(), Qt::Key_Return);
        QTRY_VERIFY(requestedOffset.x() < 40);
        QCOMPARE(requestedOffset.y(), previousY);
        QTRY_VERIFY(!menu->property("visible").toBool());
        if (captureMenus) {
            OverlayScrollBar reference(Qt::Horizontal);
            reference.setStyleSheet(ThemeManager::instance()->styleSheet());
            reference.resize(884, 16);
            reference.setRange(0, 900);
            reference.setPageStep(900);
            bool saved = false;
            QTimer::singleShot(0, &reference, [&] {
                if (auto *popup = qobject_cast<Menu *>(QApplication::activePopupWidget())) {
                    popup->setActiveAction(nullptr);
                    saved = popup->grab().save(imageDirectory.filePath("menu-reference.png"));
                    if (const auto action = popup->actions().value(activeIndex)) {
                        popup->setActiveAction(action);
                        saved = saved && popup->grab().save(imageDirectory.filePath(
                                             "menu-highlight-reference.png"));
                    }
                    popup->close();
                }
            });
            QContextMenuEvent originalMenu(QContextMenuEvent::Mouse, {12, 12},
                                           rhiViewport.mapToGlobal(start));
            QCoreApplication::sendEvent(&reference, &originalMenu);
            QVERIFY(saved);
        }
    }

    rhiBars.setMetrics(QSizeF(900, 500), QPointF(0, 0));
    flush();
    QVERIFY2((!rhiHorizontal->isVisible() && !rhiVertical->isVisible()),
             "RHI bars without overflow must be hidden");

    rhiBars.setMetrics(QSizeF(900.4, 500.4), QPointF(0, 0));
    flush();
    QVERIFY2((!rhiHorizontal->isVisible() && !rhiVertical->isVisible()),
             "subpixel layout noise must not create a false RHI scroll range");
}

void EditorInteractionTests::heldScrollThumbRemainsVisibleUntilRelease() {
    QQuickWindow window;
    window.resize(400, 200);
    EditorScrollBars bars(*window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    bars.setMetrics({800, 400}, {});
    auto *horizontal = bars.horizontalBar();
    auto *vertical = bars.verticalBar();
    QVERIFY(!vertical->handleHasFaded());
    const auto grip = horizontal->mapToScene({20, 12}).toPoint();
    QTest::mousePress(&window, Qt::LeftButton, {}, grip);
    const auto outside = grip + QPoint(20, -35);
    QTest::mouseMove(&window, outside);
    QTRY_VERIFY(vertical->handleVisibility() > 0);
    QTRY_VERIFY_WITH_TIMEOUT(vertical->handleVisibility() == 0, 5000);
    QCOMPARE(horizontal->handleVisibility(), 1.0);
    QTest::mouseRelease(&window, Qt::LeftButton, {}, outside);
    QTRY_VERIFY_WITH_TIMEOUT(horizontal->handleVisibility() == 0, 5000);
    QVERIFY(horizontal->handleHasFaded());
}

void EditorInteractionTests::touchpadAndWheelDelta() {
    QWheelEvent angleWheel(QPointF(10, 10), QPointF(10, 10), {}, QPoint(120, -240), Qt::NoButton,
                           Qt::NoModifier, Qt::NoScrollPhase, false);
    QVERIFY2((WheelInput::zoomDelta(&angleWheel, Qt::Horizontal) == 120.0 &&
              WheelInput::zoomDelta(&angleWheel, Qt::Vertical) == -240.0),
             "shared wheel delta extraction must select the requested angle axis");
    QWheelEvent pixelWheel(QPointF(10, 10), QPointF(10, 10), QPoint(3, -5), {}, Qt::NoButton,
                           Qt::NoModifier, Qt::ScrollUpdate, false);
    QVERIFY2((WheelInput::zoomDelta(&pixelWheel, Qt::Horizontal) == 12.0 &&
              WheelInput::zoomDelta(&pixelWheel, Qt::Vertical) == -20.0),
             "shared wheel delta extraction must preserve pixel-only touchpad input");
    double pixelHorizontalValue = 100.0;
    double pixelVerticalValue = 100.0;
    WheelInputController pixelScroll;
    pixelScroll.setAnimationEnabled(false);
    configureScrollTarget(pixelScroll, Qt::Horizontal, pixelHorizontalValue, 1000.0, 28.0);
    configureScrollTarget(pixelScroll, Qt::Vertical, pixelVerticalValue, 1000.0, 28.0);
    pixelScroll.handleWheel(&pixelWheel, WheelInputController::Action::HorizontalScroll,
                            Qt::Horizontal);
    pixelScroll.handleWheel(&pixelWheel, WheelInputController::Action::VerticalScroll,
                            Qt::Vertical);
    QVERIFY2((pixelHorizontalValue == 97.0 && pixelVerticalValue == 105.0),
             "touchpad scrolling must apply pixel displacement directly");
    WheelInput::DeviceState pixelInputState;
    QVERIFY2((!pixelInputState.isDiscrete(&pixelWheel)),
             "pixel-only wheel events must use touchpad direct-scroll semantics");
}

void EditorInteractionTests::discreteWheelWithPixelDelta() {
    QWheelEvent combinedWheel(QPointF(10, 10), QPointF(10, 10), QPoint(0, -120), QPoint(0, -120),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QVERIFY2((WheelInput::zoomDelta(&combinedWheel, Qt::Vertical) == -120.0),
             "mouse wheels with both delta forms must retain their angle-step magnitude");
    double combinedValue = 100.0;
    WheelInputController combinedScroll;
    combinedScroll.setAnimationEnabled(false);
    configureScrollTarget(combinedScroll, Qt::Vertical, combinedValue, 1000.0, 28.0);
    combinedScroll.handleWheel(&combinedWheel, WheelInputController::Action::VerticalScroll,
                               Qt::Vertical);
    QVERIFY2((combinedValue == 128.0),
             "one mouse wheel event must retain the legacy viewport-relative distance");
    WheelInput::DeviceState combinedInputState;
    QVERIFY2((combinedInputState.isDiscrete(&combinedWheel)),
             "a discrete mouse wheel must not be reclassified by an auxiliary pixel delta");
}

void EditorInteractionTests::horizontalAndShiftGestures() {
    QWheelEvent horizontalTouchPad(QPointF(10, 10), QPointF(10, 10), QPoint(5, 0), {}, Qt::NoButton,
                                   Qt::NoModifier, Qt::ScrollUpdate, false);
    double touchPadHorizontalValue = 100.0;
    WheelInputController touchPadHorizontalScroll;
    touchPadHorizontalScroll.setAnimationEnabled(false);
    configureScrollTarget(touchPadHorizontalScroll, Qt::Horizontal, touchPadHorizontalValue, 1000.0,
                          38.0);
    touchPadHorizontalScroll.handleWheel(&horizontalTouchPad);
    QVERIFY2((WheelInput::dominantAxis(&horizontalTouchPad) == Qt::Horizontal &&
              touchPadHorizontalValue == 95.0),
             "unmodified horizontal touchpad gestures must retain their natural scroll axis");
    QWheelEvent shiftedWheel(QPointF(10, 10), QPointF(10, 10), {}, QPoint(0, -120), Qt::NoButton,
                             Qt::ShiftModifier, Qt::NoScrollPhase, false);
    double shiftedValue = 100.0;
    WheelInputController shiftedScroll;
    shiftedScroll.setAnimationEnabled(false);
    configureScrollTarget(shiftedScroll, Qt::Horizontal, shiftedValue, 1000.0, 40.0);
    shiftedScroll.handleWheel(&shiftedWheel);
    QVERIFY2((shiftedValue == 140.0),
             "Shift-wheel gestures must continue mapping the vertical wheel to horizontal scroll");
}

void EditorInteractionTests::fractionalAndReversedWheelMotion() {
    // macOS distinguishes continuous input by the event device, not angle magnitude.
    const QPointingDevice touchpad(
        QStringLiteral("Test touchpad"), 1, QInputDevice::DeviceType::TouchPad,
        QPointingDevice::PointerType::Finger,
        QInputDevice::Capability::Position | QInputDevice::Capability::PixelScroll, 1, 0);
    QWheelEvent fineWheelDown(QPointF(10, 10), QPointF(10, 10), {}, QPoint(0, -1), Qt::NoButton,
                              Qt::NoModifier, Qt::ScrollUpdate, false, Qt::MouseEventNotSynthesized,
                              &touchpad);
    QWheelEvent fineWheelUp(QPointF(10, 10), QPointF(10, 10), {}, QPoint(0, 1), Qt::NoButton,
                            Qt::NoModifier, Qt::ScrollUpdate, false, Qt::MouseEventNotSynthesized,
                            &touchpad);
    WheelInputController fineDownScroll;
    WheelInputController fineUpScroll;
    fineDownScroll.setAnimationEnabled(false);
    fineUpScroll.setAnimationEnabled(false);
    double fineDownOffset = 100.0;
    double fineUpOffset = 100.0;
    configureScrollTarget(fineDownScroll, Qt::Vertical, fineDownOffset, 1000.0, 36.0);
    configureScrollTarget(fineUpScroll, Qt::Vertical, fineUpOffset, 1000.0, 36.0);
    for (int i = 0; i < 4; ++i) {
        fineDownScroll.handleWheel(&fineWheelDown, WheelInputController::Action::VerticalScroll,
                                   Qt::Vertical);
        fineUpScroll.handleWheel(&fineWheelUp, WheelInputController::Action::VerticalScroll,
                                 Qt::Vertical);
    }
    QCOMPARE(fineDownOffset, 101.0);
    QCOMPARE(fineUpOffset, 99.0);

    WheelInputController reversingScroll;
    reversingScroll.setAnimationEnabled(false);
    double reversingOffset = 100.0;
    configureScrollTarget(reversingScroll, Qt::Vertical, reversingOffset, 1000.0, 36.0);
    for (int i = 0; i < 2; ++i)
        reversingScroll.handleWheel(&fineWheelDown, WheelInputController::Action::VerticalScroll,
                                    Qt::Vertical);
    QCOMPARE(reversingOffset, 100.0);
    for (int i = 0; i < 4; ++i)
        reversingScroll.handleWheel(&fineWheelUp, WheelInputController::Action::VerticalScroll,
                                    Qt::Vertical);
    QCOMPARE(reversingOffset, 99.0);
}

void EditorInteractionTests::pendingWheelTargetsRespectBounds() {
    double boundedValue = 90.0;
    WheelInputController boundedWheelScroll;
    boundedWheelScroll.setAnimationEnabled(true);
    boundedWheelScroll.setTimeScale(1.0);
    configureScrollTarget(boundedWheelScroll, Qt::Vertical, boundedValue, 100.0, 20.0);
    QWheelEvent wheelTowardEnd(QPointF(10, 10), QPointF(10, 10), {}, QPoint(0, -120), Qt::NoButton,
                               Qt::NoModifier, Qt::NoScrollPhase, false);
    QWheelEvent wheelAwayFromEnd(QPointF(10, 10), QPointF(10, 10), {}, QPoint(0, 120), Qt::NoButton,
                                 Qt::NoModifier, Qt::NoScrollPhase, false);
    boundedWheelScroll.handleWheel(&wheelTowardEnd);
    boundedWheelScroll.handleWheel(&wheelTowardEnd);
    boundedWheelScroll.handleWheel(&wheelAwayFromEnd);
    QVERIFY2((boundedWheelScroll.logicalScrollValue(Qt::Vertical) == 80.0),
             "wheel targets must clamp before stacking so reversing at an edge has no dead travel");
    boundedWheelScroll.stop();

    double resizedValue = 90.0;
    double resizedMaximum = 100.0;
    WheelInputController resizedWheelScroll;
    resizedWheelScroll.setAnimationEnabled(true);
    resizedWheelScroll.setTimeScale(1.0);
    resizedWheelScroll.setScrollTarget(
        Qt::Vertical, {
                          .value = [&resizedValue] { return resizedValue; },
                          .setValue = [&resizedValue](const double value) { resizedValue = value; },
                          .boundedValue =
                              [&resizedMaximum](const double value) {
                                  return std::clamp(value, 0.0, resizedMaximum);
                              },
                          .step = [] { return 20.0; },
                          .canScroll = [] { return true; },
                      });
    resizedWheelScroll.handleWheel(&wheelTowardEnd);
    resizedMaximum = 50.0;
    resizedWheelScroll.handleWheel(&wheelAwayFromEnd);
    QVERIFY2((resizedWheelScroll.logicalScrollValue(Qt::Vertical) == 30.0),
             "range changes must re-clamp a pending wheel target before applying the next step");
    resizedWheelScroll.stop();
}

void EditorInteractionTests::wheelMotionSettingsAndExternalInputPreserveDestinations_data() {
    QTest::addColumn<int>("axis");
    QTest::addColumn<bool>("zoom");
    QTest::newRow("horizontal-scroll") << int(Qt::Horizontal) << false;
    QTest::newRow("vertical-scroll") << int(Qt::Vertical) << false;
    QTest::newRow("horizontal-zoom") << int(Qt::Horizontal) << true;
    QTest::newRow("vertical-zoom") << int(Qt::Vertical) << true;
}

void EditorInteractionTests::wheelMotionSettingsAndExternalInputPreserveDestinations() {
    QFETCH(int, axis);
    QFETCH(bool, zoom);
    const auto orientation = static_cast<Qt::Orientation>(axis);
    const auto horizontal = orientation == Qt::Horizontal;
    const Qt::KeyboardModifiers modifiers =
        zoom ? (horizontal ? Qt::ControlModifier : Qt::AltModifier)
             : (horizontal ? Qt::ShiftModifier : Qt::NoModifier);
    const QPointF position(25, 10);
    const auto anchor = horizontal ? position.x() : position.y();
    const auto delta = zoom ? 120 : -120;
    QWheelEvent forward(position, position, {}, QPoint(0, delta), Qt::NoButton, modifiers,
                        Qt::NoScrollPhase, false);
    QWheelEvent reverse(position, position, {}, QPoint(0, -delta), Qt::NoButton, modifiers,
                        Qt::NoScrollPhase, false);
    double value = zoom ? 1.0 : 50.0;
    double appliedAnchor = -1.0;
    WheelInputController controller;
    controller.setAnimationEnabled(true);
    controller.setTimeScale(1.0);
    if (zoom) {
        controller.setZoomTarget(
            orientation,
            {
                .value = [&] { return value; },
                .setValueAt =
                    [&](const double next, const double at) {
                        value = next;
                        appliedAnchor = at;
                    },
                .boundedValue = [](const double next) { return std::clamp(next, 0.5, 2.0); },
                .step = 0.4,
            });
    } else {
        configureScrollTarget(controller, orientation, value, 100.0, 20.0);
    }

    QVERIFY(controller.handleWheel(&forward));
    QTRY_VERIFY(qFuzzyCompare(value, zoom ? 1.4 : 70.0));
    if (zoom)
        QCOMPARE(appliedAnchor, anchor);
    else
        QTRY_VERIFY(!controller.logicalScrollValue(orientation).has_value());

    QVERIFY(controller.handleWheel(&forward));
    controller.setTimeScale(2.0);
    controller.setAnimationEnabled(false);
    QVERIFY(qFuzzyCompare(value, zoom ? 1.96 : 90.0));
    if (zoom)
        QCOMPARE(appliedAnchor, anchor);
    else
        QVERIFY(!controller.logicalScrollValue(orientation).has_value());

    controller.setAnimationEnabled(true);
    controller.setTimeScale(1.0);
    QVERIFY(controller.handleWheel(&reverse));
    controller.stop();
    const auto externalValue = zoom ? 0.75 : 25.0;
    value = externalValue;
    QTest::qWait(300);
    QCOMPARE(value, externalValue);
    if (!zoom)
        QVERIFY(!controller.logicalScrollValue(orientation).has_value());

    controller.setAnimationEnabled(false);
    QCOMPARE(value, externalValue);
    QVERIFY(controller.handleWheel(&forward));
    QVERIFY(qFuzzyCompare(value, zoom ? 1.05 : 45.0));
    if (zoom)
        QCOMPARE(appliedAnchor, anchor);
}

void EditorInteractionTests::wheelAndNativeZoomAnchors() {
    double zoomValue = 1.0;
    double zoomAnchor = -1.0;
    WheelInputController zoomInput;
    zoomInput.setAnimationEnabled(false);
    zoomInput.setZoomTarget(
        Qt::Horizontal,
        {
            .value = [&zoomValue] { return zoomValue; },
            .setValueAt =
                [&zoomValue, &zoomAnchor](const double value, const double anchor) {
                    zoomValue = value;
                    zoomAnchor = anchor;
                },
            .boundedValue = [](const double value) { return std::clamp(value, 0.5, 2.0); },
            .step = 0.4,
        });
    QWheelEvent controlWheel(QPointF(25, 10), QPointF(25, 10), {}, QPoint(0, 120), Qt::NoButton,
                             Qt::ControlModifier, Qt::NoScrollPhase, false);
    zoomInput.handleWheel(&controlWheel);
    QVERIFY2((qFuzzyCompare(zoomValue, 1.4) && qFuzzyCompare(zoomAnchor, 25.0)),
             "editor wheel zoom must use the shared action mapping and preserve its anchor");
    zoomInput.zoomByFactor(Qt::Horizontal, 2.0, 30.0);
    QVERIFY2((qFuzzyCompare(zoomValue, 2.0) && qFuzzyCompare(zoomAnchor, 30.0)),
             "native touchpad zoom must share the same target bounds and anchor application");

    double clampedScale = 1.0;
    double clampedOffset = 0.0;
    double peakOffset = 0.0;
    constexpr double clampedAnchor = 40.0;
    WheelInputController clampedZoom;
    clampedZoom.setAnimationEnabled(true);
    clampedZoom.setTimeScale(1.0);
    clampedZoom.setZoomTarget(
        Qt::Horizontal,
        {
            .value = [&] { return clampedScale; },
            .setValueAt =
                [&](double value, double anchor) {
                    const auto ratio = value / clampedScale;
                    clampedScale = value;
                    clampedOffset =
                        std::clamp((clampedOffset + anchor) * ratio - anchor, 0.0, 1000000.0);
                    peakOffset = std::max(peakOffset, clampedOffset);
                },
            .boundedValue = [](double value) { return std::clamp(value, 0.2, 5.0); },
            .step = 0.4,
        });
    QWheelEvent clampedZoomOut(QPointF(clampedAnchor, 10), QPointF(clampedAnchor, 10), {},
                               QPoint(0, -120), Qt::NoButton, Qt::ControlModifier,
                               Qt::NoScrollPhase, false);
    QVERIFY(clampedZoom.handleWheel(&clampedZoomOut));
    QTRY_VERIFY_WITH_TIMEOUT(qFuzzyCompare(clampedScale, 1.0 / 1.4), 1000);
    peakOffset = 0.0;
    QVERIFY(clampedZoom.handleWheel(&clampedZoomOut));
    QTRY_VERIFY_WITH_TIMEOUT(qFuzzyCompare(clampedScale, 1.0 / 1.4 / 1.4), 1000);
    QVERIFY2(peakOffset <= 1.0, "consecutive zoom-out gestures must keep the clamped edge pinned");
    clampedZoom.stop();
}

void EditorInteractionTests::controlWheelPolicies() {
    WheelProbe wheelParent;
    wheelParent.resize(300, 240);
    QWidget wheelContainer(&wheelParent);
    wheelContainer.setGeometry(0, 0, 300, 240);
    Button wheelButton(&wheelContainer);
    wheelButton.setGeometry(10, 10, 80, 30);
    wheelButton.setWheelEventPolicy(WheelEventPolicy::Consume);
    ComboBox wheelComboBox(WheelEventPolicy::Consume, &wheelContainer);
    wheelComboBox.setGeometry(10, 50, 120, 30);
    wheelComboBox.addItems({"First", "Second"});
    ComboBox defaultWheelComboBox(&wheelContainer);
    defaultWheelComboBox.setGeometry(10, 90, 120, 30);
    defaultWheelComboBox.addItems({"First", "Second"});
    ComboBox passWheelComboBox(WheelEventPolicy::Pass, &wheelContainer);
    passWheelComboBox.setGeometry(10, 130, 120, 30);
    passWheelComboBox.addItems({"First", "Second"});
    ComboBox handleWheelComboBox(WheelEventPolicy::Handle, &wheelContainer);
    handleWheelComboBox.setGeometry(10, 170, 120, 30);
    handleWheelComboBox.addItems({"First", "Second"});
    wheelParent.show();
    flush();
    const auto buttonIgnored = !sendWheelEvent(&wheelButton);
    const auto comboBoxIgnored = !sendWheelEvent(&wheelComboBox);
    const auto defaultComboBoxIgnored = !sendWheelEvent(&defaultWheelComboBox);
    QVERIFY2((wheelParent.receivedWheelEvents == 0 && buttonIgnored && comboBoxIgnored &&
              defaultComboBoxIgnored && wheelComboBox.currentIndex() == 0 &&
              defaultWheelComboBox.currentIndex() == 0),
             "default and consume policies must preserve ignored wheel input without changing "
             "selection");
    wheelButton.setWheelEventPolicy(WheelEventPolicy::Pass);
    const auto buttonPassed = sendWheelEvent(&wheelButton);
    QVERIFY2((wheelParent.receivedWheelEvents == 1 && buttonPassed),
             "buttons must support forwarding wheel input to their parent");
    const auto comboBoxPassed = sendWheelEvent(&passWheelComboBox);
    QVERIFY2((wheelParent.receivedWheelEvents == 2 && comboBoxPassed &&
              passWheelComboBox.currentIndex() == 0),
             "combo boxes must support forwarding wheel input to their parent");
    const auto comboBoxHandled = sendWheelEvent(&handleWheelComboBox);
    QVERIFY2((wheelParent.receivedWheelEvents == 2 && comboBoxHandled &&
              handleWheelComboBox.currentIndex() == 1),
             "combo boxes must retain explicit wheel selection handling");
}
