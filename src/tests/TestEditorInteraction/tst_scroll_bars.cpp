#include "tst_editor_interaction.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/PointerEvents.h"

#include <QtTest/QTest>
#include <lite/GUI/Controls/WheelInputController.h>

#include "UI/Views/Common/EditorScrollBars.h"

#include <QGuiApplication>
#include <QWheelEvent>
#include <QQuickWindow>
#include <QPointingDevice>
#include <QAccessible>
#include <QContextMenuEvent>
#include <QQmlComponent>
#include <QQmlEngine>

#include <algorithm>

namespace {

    class ContentYRecorder final : public QObject {
        Q_OBJECT
    public:
        explicit ContentYRecorder(QObject *viewport) : m_viewport(viewport) {
            connect(viewport, SIGNAL(contentYChanged()), this, SLOT(record()));
        }

        QList<qreal> values;

    private slots:
        void record() {
            values.append(m_viewport->property("contentY").toReal());
        }

    private:
        QObject *m_viewport;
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

    void flush() {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents();
    }
} // namespace

void EditorInteractionTests::formScrollReboundsForDirectInput_data() {
    QTest::addColumn<QInputDevice::DeviceType>("device");
    QTest::addColumn<bool>("promoted");
    QTest::newRow("touch") << QInputDevice::DeviceType::TouchScreen << false;
    QTest::newRow("pen") << QInputDevice::DeviceType::Stylus << false;
    QTest::newRow("promoted-pen") << QInputDevice::DeviceType::Stylus << true;
    QTest::newRow("touchpad") << QInputDevice::DeviceType::TouchPad << false;
    QTest::newRow("system-touchpad") << QInputDevice::DeviceType::Mouse << true;
    QTest::newRow("mouse") << QInputDevice::DeviceType::Mouse << false;
}

void EditorInteractionTests::formScrollReboundsForDirectInput() {
    QFETCH(QInputDevice::DeviceType, device);
    QFETCH(bool, promoted);
    QQmlEngine engine;
    QQmlComponent form(&engine);
    form.setData(R"(
        import QtQuick
        import "qrc:/ui" as Ui
        Ui.FormScrollView {
            width: 320
            height: 240
            contentHeight: 900
            Rectangle { width: 300; height: 900 }
        }
    )",
                 QUrl(QStringLiteral("qrc:/tests/ScrollForm.qml")));
    QVERIFY2(form.isReady(), qPrintable(form.errorString()));
    QQuickWindow window;
    window.resize(320, 240);
    std::unique_ptr<QObject> root(form.create());
    auto *area = qobject_cast<QQuickItem *>(root.get());
    QVERIFY2(area, qPrintable(form.errorString()));
    area->setParentItem(window.contentItem());
    auto *view = area->property("contentItem").value<QQuickItem *>();
    QVERIFY(view);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto position = [&] {
        return view->property("contentY").toDouble() - view->property("originY").toDouble();
    };
    QCOMPARE(position(), 0.);
    const QPoint start(120, 56);
    const QPoint end(120, 185);
    using Device = QInputDevice::DeviceType;
    if (device == Device::TouchScreen) {
        auto touch = QTest::touchEvent(&window, QTest::createTouchDevice(), false);
        touch.press(0, start).commit();
        const auto release = qScopeGuard([&] { touch.release(0, end).commit(); });
        QVERIFY(TestSupport::moveTouchAcrossFrames(window, touch, 0, start, end));
        QTRY_VERIFY(position() < 0);
    } else if (device == Device::Stylus) {
        const QPointingDevice pen(
            "pen", 3, device, QPointingDevice::PointerType::Pen,
            QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
        ulong timestamp = 100;
        const auto send = [&](QEvent::Type type, QPoint point) {
            const bool press = type == QEvent::TabletPress;
            const bool release = type == QEvent::TabletRelease;
            const auto button = press || release ? Qt::LeftButton : Qt::NoButton;
            const auto buttons = release ? Qt::NoButton : Qt::LeftButton;
            if (!promoted) {
                TestSupport::sendTabletEvent(window, pen, type, point, release ? 0 : .8, button,
                                             buttons, timestamp += 16);
                return;
            }
            // Unhandled tablet events arrive as mouse events carrying the pen device.
            const auto mouse = press ? QEvent::MouseButtonPress
                                     : (release ? QEvent::MouseButtonRelease : QEvent::MouseMove);
            QMouseEvent event(mouse, point, window.mapToGlobal(point), button, buttons,
                              Qt::NoModifier, &pen);
            event.setTimestamp(timestamp += 16);
            QCoreApplication::sendEvent(&window, &event);
        };
        send(QEvent::TabletPress, start);
        const auto release = qScopeGuard([&] { send(QEvent::TabletRelease, end); });
        for (int step = 1; step <= 5; ++step)
            send(QEvent::TabletMove, start + (end - start) * step / 5);
        QVERIFY(position() < 0);
    } else {
        const auto capabilities =
            QInputDevice::Capability::Position | QInputDevice::Capability::PixelScroll;
        const auto *pointer = device == Device::Mouse
                                  ? QPointingDevice::primaryPointingDevice()
                                  : QTest::createTouchDevice(device, capabilities);
        const auto send = [&](Qt::ScrollPhase phase, int pixels, int angle) {
            // Wayland sends finger scrolls from the seat's primary pointer.
            // The zero-delta begin does not carry the synthesized source flag.
            const auto source = promoted && phase != Qt::ScrollBegin
                                    ? Qt::MouseEventSynthesizedBySystem
                                    : Qt::MouseEventNotSynthesized;
            QWheelEvent event(start, window.mapToGlobal(start), {0, pixels}, {0, angle},
                              Qt::NoButton, Qt::NoModifier, phase, false, source, pointer);
            QCoreApplication::sendEvent(&window, &event);
        };
        if (device == Device::Mouse) {
            send(Qt::NoScrollPhase, 0, 120);
            QCOMPARE(position(), 0.);
        }
        if (device == Device::TouchPad || promoted) {
            send(Qt::ScrollBegin, 0, 0);
            send(Qt::ScrollUpdate, 55, 110);
            QVERIFY(position() < 0 && position() > -55);
            send(Qt::ScrollEnd, 0, 0);
        }
    }
    QTRY_COMPARE(position(), 0.);
}

void EditorInteractionTests::touchpadScrollRespectsNestedViewports() {
    const auto animations = TestSupport::enableAnimationsForScope();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import "qrc:/ui" as Ui
        Flickable {
            id: outer
            width: 320; height: 240
            contentHeight: 600; contentWidth: width
            flickableDirection: Flickable.VerticalFlick
            Ui.ScrollGesture { viewport: outer }
            Flickable {
                id: inner
                objectName: "inner"
                width: 300; height: 140
                contentWidth: 700; contentHeight: height
                flickableDirection: Flickable.HorizontalFlick
                Ui.ScrollGesture { viewport: inner }
            }
        }
    )",
                      QUrl(QStringLiteral("qrc:/tests/NestedScrolling.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QQuickWindow window;
    window.resize(320, 240);
    std::unique_ptr<QObject> root(component.create());
    auto *outer = qobject_cast<QQuickItem *>(root.get());
    QVERIFY(outer);
    auto *inner = outer->findChild<QQuickItem *>("inner");
    QVERIFY(inner);
    outer->setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *device = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad);
    quint64 timestamp = 100;
    const auto send = [&](Qt::ScrollPhase phase, QPoint pixels = {}) {
        const QPoint at(100, 80);
        QWheelEvent event(at, window.mapToGlobal(at), pixels, pixels * 2, Qt::NoButton,
                          Qt::NoModifier, phase, false, Qt::MouseEventSynthesizedBySystem, device);
        event.setTimestamp(timestamp += 16);
        QCoreApplication::sendEvent(&window, &event);
    };
    send(Qt::ScrollBegin);
    send(Qt::ScrollUpdate, {0, 48});
    QVERIFY(outer->property("contentY").toReal() < 0);
    // A small change in direction must not transfer the end to the inner view.
    send(Qt::ScrollUpdate, {-8, 2});
    QCOMPARE(inner->property("contentX").toReal(), 0.);
    send(Qt::ScrollEnd);
    QTRY_COMPARE(outer->property("contentY").toReal(), 0.);

    // Precision touchpad packets on Windows end without system momentum.
    send(Qt::ScrollBegin, {0, -12});
    send(Qt::ScrollUpdate, {0, -32});
    send(Qt::ScrollEnd);
    QTRY_VERIFY(outer->property("contentY").toReal() > 44.);
    outer->setProperty("contentY", 0.);

    send(Qt::ScrollBegin, {-60, 0});
    send(Qt::ScrollUpdate, {-36, 0});
    QCOMPARE(inner->property("contentX").toReal(), 96.);
    send(Qt::ScrollMomentum, {-12, 0});
    send(Qt::ScrollEnd);
    // The system already coasted horizontally. No second glide should
    // move the inner view while the outer one rebounds.
    send(Qt::ScrollBegin, {0, 48});
    QVERIFY(outer->property("contentY").toReal() < 0);
    send(Qt::ScrollEnd);
    QTRY_COMPARE(outer->property("contentY").toReal(), 0.);
    QCOMPARE(inner->property("contentX").toReal(), 108.);

    send(Qt::ScrollBegin, {150, 0});
    QVERIFY(inner->property("contentX").toReal() < 0);
    send(Qt::ScrollEnd);
    inner->setProperty("contentX", 20.);
    ThemeManager::instance()->setAnimationSettings(false, 1.);
    QCOMPARE(inner->property("contentX").toReal(), 20.);
    QCOMPARE(outer->property("contentY").toReal(), 0.);
}

void EditorInteractionTests::choicePopupOverscrollStaysUnderPointer_data() {
    QTest::addColumn<QInputDevice::DeviceType>("device");
    QTest::addColumn<bool>("atEnd");
    QTest::newRow("touchpad-top") << QInputDevice::DeviceType::TouchPad << false;
    QTest::newRow("touchpad-bottom") << QInputDevice::DeviceType::TouchPad << true;
    QTest::newRow("touchscreen-top") << QInputDevice::DeviceType::TouchScreen << false;
    QTest::newRow("touchscreen-bottom") << QInputDevice::DeviceType::TouchScreen << true;
}

void EditorInteractionTests::choicePopupOverscrollStaysUnderPointer() {
    QFETCH(QInputDevice::DeviceType, device);
    QFETCH(bool, atEnd);
    const auto animations = TestSupport::enableAnimationsForScope();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls.Basic as Basic
        import "qrc:/ui" as Ui
        Item {
            width: 320; height: 400
            Ui.ThemedChoice {
                id: choice
                objectName: "choice"
                width: 180; height: 32
                model: {
                    const values = []
                    for (let i = 0; i < 24; ++i)
                        values.push("Option " + i)
                    return values
                }
                popupType: Basic.Popup.Window
                wheelEnabled: true
                maximumPopupHeight: 240
            }
        }
    )",
                      QUrl(QStringLiteral("qrc:/tests/ChoicePopupOverscroll.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QQuickWindow window;
    window.resize(320, 400);
    std::unique_ptr<QObject> root(component.create());
    auto *item = qobject_cast<QQuickItem *>(root.get());
    QVERIFY2(item, qPrintable(component.errorString()));
    item->setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *choice = item->findChild<QQuickItem *>(QStringLiteral("choice"));
    QVERIFY(choice);
    auto *popup = choice->property("popup").value<QObject *>();
    QVERIFY(popup);
    QVERIFY(QMetaObject::invokeMethod(popup, "open"));
    auto *list = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(list);
    QTRY_VERIFY(list->window() && list->window()->isVisible());
    QQuickWindow *popupWindow = list->window();
    QVERIFY(QTest::qWaitForWindowExposed(popupWindow));
    QSignalSpy frames(popupWindow, &QQuickWindow::afterAnimating);
    const auto contentY = [list] { return list->property("contentY").toReal(); };
    const qreal top = list->property("originY").toReal();
    const qreal bottom =
        top + std::max(0.0, list->property("contentHeight").toReal() - list->height());
    QVERIFY2(bottom - top > list->height() / 2,
             "the popup must have enough options to overscroll both ways");
    const qreal boundary = atEnd ? bottom : top;
    if (atEnd) {
        list->setProperty("contentY", bottom);
        QTRY_COMPARE(contentY(), bottom);
    }
    const QPointF center(list->width() / 2, list->height() / 2);
    const QPoint hoverPoint = list->mapToScene(center).toPoint();
    TestSupport::hoverWindowAtGlobal(window, window.mapToGlobal(QPoint(4, window.height() - 4)));
    TestSupport::hoverWindowAtGlobal(*popupWindow, popupWindow->mapToGlobal(hoverPoint));
    QTRY_VERIFY(choice->property("highlightedIndex").toInt() > 0);
    const int hoveredIndex = choice->property("highlightedIndex").toInt();
    const auto *pointer = QTest::createTouchDevice(
        device, QInputDevice::Capability::Position | QInputDevice::Capability::PixelScroll);
    QVERIFY(pointer);
    ContentYRecorder recorder(list);
    quint64 timestamp = 100;
    const auto send = [&](Qt::ScrollPhase phase, QPoint pixels) {
        QWheelEvent event(hoverPoint, popupWindow->mapToGlobal(hoverPoint), pixels, pixels * 2,
                          Qt::NoButton, Qt::NoModifier, phase, false, Qt::MouseEventNotSynthesized,
                          pointer);
        event.setTimestamp(timestamp += 16);
        QCoreApplication::sendEvent(popupWindow, &event);
    };
    send(Qt::ScrollBegin, {});
    const int step = atEnd ? -24 : 24;
    for (int i = 0; i < 4; ++i) {
        recorder.values.clear();
        send(Qt::ScrollUpdate, {0, step});
        const auto displaced = [&] {
            return atEnd ? contentY() > boundary : contentY() < boundary;
        };
        QVERIFY2(displaced(), "the wheel update must displace the list past the boundary");
        popupWindow->update();
        QVERIFY2(frames.wait(1000), "the popup did not render a frame");
        QVERIFY2(displaced(), "hover must not snap the active overscroll back to its boundary");
        for (const qreal value : recorder.values)
            QVERIFY2(atEnd ? value > boundary : value < boundary,
                     "hover must not interrupt the overscroll at any point in the frame");
    }
    const qreal displacedBeforeRelease = contentY();
    recorder.values.clear();
    send(Qt::ScrollEnd, {});
    QTRY_COMPARE(contentY(), boundary);
    bool reboundedThroughIntermediatePosition = false;
    constexpr qreal tolerance = 0.001;
    for (const qreal value : recorder.values) {
        QVERIFY2(atEnd ? value >= boundary - tolerance : value <= boundary + tolerance,
                 "the rebound must stay on the boundary side");
        if (atEnd)
            reboundedThroughIntermediatePosition |=
                value > boundary && value < displacedBeforeRelease;
        else
            reboundedThroughIntermediatePosition |=
                value < boundary && value > displacedBeforeRelease;
    }
    QVERIFY2(reboundedThroughIntermediatePosition,
             "the rebound must animate back instead of snapping to its boundary");

    const int targetIndex = atEnd ? 17 : 1;
    QVERIFY(targetIndex != hoveredIndex);
    QQuickItem *targetOption = nullptr;
    QVERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(targetOption), targetIndex) &&
            targetOption && targetOption->isVisible());
    const QPoint targetPoint =
        targetOption->mapToScene(targetOption->boundingRect().center()).toPoint();
    QTest::mouseMove(popupWindow, targetPoint);
    QTRY_COMPARE(choice->property("highlightedIndex").toInt(), targetIndex);
}

void EditorInteractionTests::choicePopupTouchOverscrollStaysUnderFinger() {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls.Basic as Basic
        import "qrc:/ui" as Ui
        Item {
            width: 320; height: 400
            Ui.ThemedChoice {
                id: choice
                objectName: "choice"
                width: 180; height: 32
                model: {
                    const values = []
                    for (let i = 0; i < 24; ++i)
                        values.push("Option " + i)
                    return values
                }
                popupType: Basic.Popup.Window
                wheelEnabled: true
                maximumPopupHeight: 240
            }
        }
    )",
                      QUrl(QStringLiteral("qrc:/tests/ChoicePopupTouchOverscroll.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QQuickWindow window;
    window.resize(320, 400);
    std::unique_ptr<QObject> root(component.create());
    auto *item = qobject_cast<QQuickItem *>(root.get());
    QVERIFY2(item, qPrintable(component.errorString()));
    item->setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *choice = item->findChild<QQuickItem *>(QStringLiteral("choice"));
    QVERIFY(choice);
    auto *popup = choice->property("popup").value<QObject *>();
    QVERIFY(popup);
    QVERIFY(QMetaObject::invokeMethod(popup, "open"));
    auto *list = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(list);
    QTRY_VERIFY(list->window() && list->window()->isVisible());
    QQuickWindow *popupWindow = list->window();
    QVERIFY(QTest::qWaitForWindowExposed(popupWindow));
    const auto contentY = [list] { return list->property("contentY").toReal(); };
    ContentYRecorder recorder(list);
    const QPoint start(list->width() / 2, 24);
    const QPoint end(list->width() / 2, 184);
    auto touch = QTest::touchEvent(popupWindow, QTest::createTouchDevice(), false);
    touch.press(0, start).commit();
    auto release = qScopeGuard([&] { touch.release(0, end).commit(); });
    QVERIFY(TestSupport::moveTouchAcrossFrames(*popupWindow, touch, 0, start, end));
    QVERIFY2(contentY() < 0, "touch overscroll must follow the finger beyond the top");
    QVERIFY(!recorder.values.isEmpty());
    for (const qreal value : recorder.values)
        QVERIFY2(value < 0, "touch overscroll must not jump to the top while the finger drags");
    release.dismiss();
    recorder.values.clear();
    touch.release(0, end).commit();
    QTRY_COMPARE(contentY(), 0.);
    QVERIFY(recorder.values.size() > 1);
    for (qsizetype i = 0; i + 1 < recorder.values.size(); ++i)
        QVERIFY2(recorder.values.at(i) < 0, "touch rebound must animate instead of jumping to top");
    QCOMPARE(recorder.values.last(), 0.);
}

void EditorInteractionTests::editorScrollBars() {
    QQuickWindow window;
    window.resize(900, 500);
    EditorScrollBars bars(*window.contentItem());
    QPointF requestedOffset(-1, -1);
    QObject::connect(&bars, &EditorScrollBars::offsetChangeRequested, &window,
                     [&requestedOffset](const QPointF &offset) { requestedOffset = offset; });
    bars.setMetrics(QSizeF(1800, 1000), QPointF(0, 0), QSizeF(90, 50));
    window.show();
    flush();

    auto *horizontalBar = bars.horizontalBar();
    auto *verticalBar = bars.verticalBar();
    QVERIFY2((horizontalBar->maximum() == 900 && horizontalBar->pageStep() == 900),
             "horizontal metrics must describe one visible page");
    QVERIFY2((verticalBar->maximum() == 500 && verticalBar->pageStep() == 500),
             "vertical metrics must describe one visible page");
    QVERIFY2((horizontalBar->isVisible() && verticalBar->isVisible()),
             "scroll bars with overflow must be visible");
    QVERIFY2((horizontalBar->width() == 884 && verticalBar->height() == 484),
             "scroll bars must leave the bottom-right corner unobstructed");

    horizontalBar->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(&window, Qt::Key_End);
    flush();
    QVERIFY2((requestedOffset == QPointF(900, 0)),
             "keyboard input on a scroll bar must request the corresponding camera offset");

    bars.setMetrics({1350, 750}, {50, 50});
    QCOMPARE(horizontalBar->maximum(), 450);
    QCOMPARE(verticalBar->maximum(), 250);
    QCOMPARE(horizontalBar->pageStep(), 900);
    QCOMPARE(verticalBar->pageStep(), 500);
    QTest::keyClick(&window, Qt::Key_End);
    QTRY_COMPARE(requestedOffset.x(), 450.0);

    bars.setMetrics({1800, 1000}, {0, 0}, {90, 50});
    const auto start = horizontalBar->mapToScene({12, 12}).toPoint();
    QTest::mousePress(&window, Qt::LeftButton, {}, start);
    QTest::mouseMove(&window, start + QPoint(320, -40));
    QVERIFY(requestedOffset.x() > 500 && requestedOffset.x() < 900);
    // Leaving the bar while dragging keeps its thumb visible through the idle timeout.
    QTRY_COMPARE_WITH_TIMEOUT(verticalBar->handleVisibility(), 0.0, 5000);
    QCOMPARE(horizontalBar->handleVisibility(), 1.0);
    QTest::mouseRelease(&window, Qt::LeftButton, {}, start + QPoint(320, -40));
    QCOMPARE(requestedOffset.y(), 0.0);
    QTRY_COMPARE_WITH_TIMEOUT(horizontalBar->handleVisibility(), 0.0, 5000);

    auto *accessible = QAccessible::queryAccessibleInterface(horizontalBar);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::ScrollBar);
    QVERIFY(!accessible->text(QAccessible::Name).isEmpty());
    auto *values = accessible->valueInterface();
    QVERIFY(values);
    QCOMPARE(values->maximumValue().toInt(), 900);
    values->setCurrentValue(280);
    QCOMPARE(requestedOffset, QPointF(280, 0));

    auto *touchDevice = QTest::createTouchDevice();
    const QPoint verticalStart = verticalBar->mapToScene({12, 12}).toPoint();
    auto touch = QTest::touchEvent(&window, touchDevice);
    touch.press(0, verticalStart, &window).commit();
    touch.move(0, verticalStart + QPoint(-50, 160), &window).commit();
    touch.release(0, verticalStart + QPoint(-50, 160), &window).commit();
    QCOMPARE(requestedOffset.x(), 280.0);
    QVERIFY(requestedOffset.y() > 250 && requestedOffset.y() < 450);

    const auto previousY = requestedOffset.y();
    const QPointF wheelPoint = horizontalBar->mapToScene({20, 10});
    QWheelEvent trackpad(wheelPoint, window.mapToGlobal(wheelPoint), {0, -30}, {}, Qt::NoButton,
                         Qt::NoModifier, Qt::ScrollUpdate, false);
    QCoreApplication::sendEvent(&window, &trackpad);
    QCOMPARE(requestedOffset, QPointF(310, previousY));

    {
        QContextMenuEvent menuEvent(QContextMenuEvent::Mouse, start, window.mapToGlobal(start));
        QCoreApplication::sendEvent(&window, &menuEvent);
        auto *menu = horizontalBar->property("activeMenu").value<QObject *>();
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("opened").toBool());
        auto *menuContent = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(menuContent);
        QTRY_VERIFY(menuContent->window());
        QVERIFY(menuContent->width() >= QFontMetrics(QGuiApplication::font())
                                            .horizontalAdvance(QCoreApplication::translate(
                                                "OverlayScrollBar", "Scroll here")));
        QTest::keyClick(menuContent->window(), Qt::Key_Down);
        QTRY_VERIFY(menu->property("currentIndex").toInt() >= 0);
        QTest::keyClick(menuContent->window(), Qt::Key_Return);
        QTRY_VERIFY(requestedOffset.x() < 40);
        QCOMPARE(requestedOffset.y(), previousY);
        QTRY_VERIFY(!menu->property("visible").toBool());

        bars.setMetrics({2400, 1600}, requestedOffset, {90, 50});
        for (auto *bar : {horizontalBar, verticalBar}) {
            const bool horizontal = bar == horizontalBar;
            const auto position = TestSupport::quickCenter(bar);
            const auto choose = [&](const char *text) {
                QContextMenuEvent event(QContextMenuEvent::Mouse, position,
                                        window.mapToGlobal(position));
                QCoreApplication::sendEvent(&window, &event);
                auto *popup = bar->property("activeMenu").value<QObject *>();
                QVERIFY(popup);
                QTRY_VERIFY(popup->property("opened").toBool());
                auto *contents = popup->property("contentItem").value<QQuickItem *>();
                const auto label = QCoreApplication::translate("OverlayScrollBar", text);
                auto *action = TestSupport::findQuickItem(contents, [&](QQuickItem *item) {
                    return item->isVisible() && item->property("text").toString() == label;
                });
                QVERIFY(action && action->isEnabled() && action->window());
                QTest::mouseClick(action->window(), Qt::LeftButton, {},
                                  TestSupport::quickCenter(action));
                QTRY_VERIFY(!popup->property("visible").toBool());
            };
            const auto offset = [&] {
                return horizontal ? requestedOffset.x() : requestedOffset.y();
            };
            choose(horizontal ? "Right edge" : "Bottom");
            QCOMPARE(offset(), horizontal ? 1500.0 : 1100.0);
            choose(horizontal ? "Page left" : "Page up");
            QCOMPARE(offset(), 600.0);
            choose(horizontal ? "Scroll left" : "Scroll up");
            QCOMPARE(offset(), horizontal ? 510.0 : 550.0);
        }
    }

    bars.setMetrics(QSizeF(900, 500), QPointF(0, 0));
    flush();
    QVERIFY2((!horizontalBar->isVisible() && !verticalBar->isVisible()),
             "scroll bars without overflow must be hidden");

    bars.setMetrics(QSizeF(900.4, 500.4), QPointF(0, 0));
    flush();
    QVERIFY2((!horizontalBar->isVisible() && !verticalBar->isVisible()),
             "subpixel layout noise must not create a false scroll range");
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
    QVERIFY2((combinedValue == 128.0), "one wheel notch must scroll by the configured step");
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

    const auto initial = value;
    QVERIFY(controller.handleWheel(&forward));
    QVERIFY(controller.handleWheel(&reverse));
    controller.setAnimationEnabled(false);
    QCOMPARE(value, initial);
    controller.setAnimationEnabled(true);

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
    controller.setAnimationEnabled(false);
    QCOMPARE(value, externalValue);
    if (!zoom)
        QVERIFY(!controller.logicalScrollValue(orientation).has_value());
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

#include "tst_scroll_bars.moc"
