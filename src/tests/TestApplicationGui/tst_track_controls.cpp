#include "tst_application_gui.h"
#include "UI/Views/Common/EditorScrollBars.h"
#include "UI/Views/Common/TimelineItem.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Audio/AudioContext.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListHeaderView.h"
#include <QQuickWindow>
#include "UI/Views/TrackEditor/TrackListView.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneItem.h"
#include "UI/Views/MixConsole/MixConsoleView.h"
#include "UI/Views/MixConsole/ChannelView.h"
#include "UI/Views/MixConsole/MixConsoleModel.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/InlineEditLabel.h>
#include <lite/GUI/Controls/LevelMeterItem.h>
#include <lite/GUI/Controls/MixerSliderItem.h>
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <TalcsDspx/DspxTrackContext.h>

#include <QAccessible>
#include <QApplication>
#include <QInputMethodEvent>
#include <QHBoxLayout>
#include <QLocale>
#include <QContextMenuEvent>
#include <QCursor>
#include <QHoverEvent>
#include <QImage>
#include <QPixmap>
#include <QKeySequence>
#include <QLineEdit>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QQuickItemGrabResult>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QScreen>
#include <QTimer>
#include <QTouchEvent>
#include <QTransform>
#include <QWindow>
#include <QWheelEvent>
#include <QScrollBar>
#include <QtMath>
#include <algorithm>
#include <optional>
#include <QtTest/QTest>

void ApplicationGuiTests::trackSeparatorsFollowTheClientPixelGrid_data() {
    QTest::addColumn<QString>("themeId");
    QTest::newRow("light") << QStringLiteral("lite-light");
    QTest::newRow("dark") << QStringLiteral("lite-dark");
}

void ApplicationGuiTests::trackSeparatorsFollowTheClientPixelGrid() {
    QFETCH(QString, themeId);
    auto *theme = ThemeManager::instance();
    const auto previous = theme->currentThemeId();
    const auto restoreTheme = qScopeGuard([&] { theme->applyThemePreference(previous); });
    QVERIFY(theme->applyThemePreference(themeId));

    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TestSupport::TrackEditorWindow window;
    window.resize(760, 500);
    QQuickItem slot(window.contentItem());
    slot.setSize(window.size());
    window.editor().attachQuickPresentation(&slot);
    for (int row = 0; row < 3; ++row) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Track %1").arg(row + 1);
        draft.colorIndex = row;
        QVERIFY(runtime.project().insertTrack(commandContext(), row, draft));
    }
    auto *sidebar = window.findChild<TrackListView *>();
    auto *canvas = window.findChild<TrackCanvasItem *>();
    auto *signature = window.findChild<InfoLaneItem *>(QStringLiteral("timeSignatureLaneView"));
    QVERIFY(sidebar && canvas && signature);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTRY_VERIFY(TestSupport::sidebarRow(sidebar, 2));
    QTest::mouseMove(&window, QPoint(0, 0));
    const auto *list = sidebar->rootObject();
    const auto dpr = window.effectiveDevicePixelRatio();

    for (const auto phase : {0.0, 0.25, 0.5}) {
        // Exercise fractional client alignment even on a 1x display.
        const auto logicalStart = canvas->mapToScene({}).y() - slot.y();
        slot.setPosition({phase / dpr, (qFloor(logicalStart * dpr) + phase) / dpr - logicalStart});
        const auto origin = canvas->mapToScene({});
        const auto frame = window.grabWindow().convertToFormat(QImage::Format_RGB32);
        QVERIFY(!frame.isNull());
        const auto physical = [dpr](QPointF point) { return (point * dpr).toPoint(); };
        const auto verifyRule = [&](QPointF expectedCenter, QPoint across) {
            const auto center = physical(expectedCenter);
            const int radius = qCeil(2 * dpr);
            const int outside = radius + qCeil(dpr);
            const auto before = center - across * outside;
            const auto after = center + across * outside;
            QVERIFY(frame.rect().contains(before) && frame.rect().contains(after));
            const auto backgroundBefore = frame.pixel(before);
            const auto backgroundAfter = frame.pixel(after);
            QList<int> coveredPixels;
            for (int i = -radius; i <= radius; ++i) {
                const auto pixel = frame.pixel(center + across * i);
                if (pixel != backgroundBefore && pixel != backgroundAfter)
                    coveredPixels.append(i);
            }
            QVERIFY2(!coveredPixels.isEmpty(),
                     qPrintable(QStringLiteral("No separator at %1").arg(QDebug::toString(center))));
            QCOMPARE(coveredPixels.size(), coveredPixels.last() - coveredPixels.first() + 1);
            QVERIFY(coveredPixels.size() <= qCeil(dpr) + 1);
        };
        const auto sidebarX = list->mapToScene({175, 0}).x();
        const auto canvasX = origin.x() + 43;
        verifyRule({sidebarX, origin.y() + 0.5}, {0, 1});
        verifyRule({canvasX, origin.y() + 0.5}, {0, 1});
        verifyRule({canvasX, signature->mapToScene({}).y() + 0.5}, {0, 1});
        for (int rowIndex = 0; rowIndex < 2; ++rowIndex) {
            const auto row = sidebar->rowRect(rowIndex);
            const auto bottom = list->mapToScene(row.bottomLeft()).y();
            verifyRule({sidebarX, bottom - 0.5}, {0, 1});
        }
        const auto append = list->mapToScene(sidebar->rowRect(3).topLeft()).y();
        verifyRule({sidebarX, append + 0.5}, {0, 1});
        verifyRule({origin.x() - 0.5, append + 20}, {1, 0});

        for (int index : {0, 1}) {
            const auto *row = TestSupport::sidebarRow(sidebar, index);
            const auto *label = TestSupport::sidebarControl(sidebar, index, QStringLiteral("trackIndex"));
            QVERIFY(row && label);
            const auto color = row->property("indexColor").value<QColor>();
            const auto band = label->mapRectToScene(label->boundingRect());
            const auto area = QRectF(band.topLeft() * dpr, band.size() * dpr)
                                  .toAlignedRect().adjusted(-1, -1, 1, 1);
            QVERIFY(frame.rect().contains(area));
            const auto inside = physical({band.right() - 6, band.top() + 8});
            const auto filled = [&](int x, int y) { return frame.pixelColor(x, y) == color; };
            QVERIFY(filled(inside.x(), inside.y()));
            int left = area.left(), right = area.right();
            int top = area.top(), bottom = area.bottom();
            while (left < inside.x() && !filled(left, inside.y()))
                ++left;
            while (right > inside.x() && !filled(right, inside.y()))
                --right;
            while (top < inside.y() && !filled(inside.x(), top))
                ++top;
            while (bottom > inside.y() && !filled(inside.x(), bottom))
                --bottom;
            QVERIFY(right - left > 10 * dpr && bottom - top > 20 * dpr);
            QVERIFY(!filled(left, top) && !filled(left, bottom));
            for (int y = top; y <= bottom; ++y)
                QVERIFY2(filled(right, y), qPrintable(QDebug::toString(QPoint(right, y))));
        }
    }

    QQuickWindow scrollWindow;
    const bool light = themeId == QStringLiteral("lite-light");
    const auto background = light ? QColor(246, 247, 250) : QColor(37, 40, 47);
    const auto foreground = light ? QColor(28, 30, 34) : QColor(238, 240, 248);
    scrollWindow.resize(900, 500);
    scrollWindow.setColor(background);
    EditorScrollBars bars(*scrollWindow.contentItem());
    bars.setMetrics({1350, 750}, {0, 0});
    auto *horizontalBar = bars.horizontalBar();
    auto *verticalBar = bars.verticalBar();
    for (auto *bar : {horizontalBar, verticalBar}) {
        bar->setAnimationEnabled(false);
        bar->setHandleColor(foreground);
        bar->showActivity();
    }
    scrollWindow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&scrollWindow));
    // Each thumb must blend with the canvas beneath it and leave the shared corner clear.
    for (const bool expanded : {false, true}) {
        horizontalBar->setHovered(expanded);
        verticalBar->setHovered(expanded);
        const auto inset = expanded ? 9.5 : 11.5;
        const auto horizontal = horizontalBar->mapToScene({45, inset});
        const auto vertical = verticalBar->mapToScene({inset, 45});
        const auto opacity = expanded ? 0.35 : 0.25;
        const auto matches = [&](const QColor &pixel) {
            const auto channelMatches = [opacity](int actual, int base, int ink) {
                return qAbs(actual - qRound(base + (ink - base) * opacity)) <= 2;
            };
            return channelMatches(pixel.red(), background.red(), foreground.red()) &&
                   channelMatches(pixel.green(), background.green(), foreground.green()) &&
                   channelMatches(pixel.blue(), background.blue(), foreground.blue());
        };
        QImage image;
        const auto physical = [&](QPointF position) {
            return QPoint(qFloor(position.x() * image.width() / scrollWindow.width()),
                          qFloor(position.y() * image.height() / scrollWindow.height()));
        };
        const auto hasBlend = [&](QPointF position, QPoint across) {
            const auto center = physical(position);
            for (int n = -2; n <= 2; ++n) {
                const auto point = center + across * n;
                if (image.rect().contains(point) && matches(image.pixelColor(point)))
                    return true;
            }
            return false;
        };
        const auto composited = [&] {
            image = scrollWindow.grabWindow();
            return !image.isNull() && hasBlend(horizontal, {0, 1}) && hasBlend(vertical, {1, 0});
        };
        const auto diagnostic = [&] {
            if (image.isNull())
                return QStringLiteral("The scroll bar window did not return a frame");
            return QStringLiteral("Expanded %1, frame %2, horizontal %3, vertical %4")
                .arg(expanded)
                .arg(QDebug::toString(image.size()),
                     QDebug::toString(image.pixelColor(physical(horizontal))),
                     QDebug::toString(image.pixelColor(physical(vertical))));
        };
        QTRY_VERIFY2(composited(), qPrintable(diagnostic()));
        QCOMPARE(image.pixelColor(physical({892, 492})), background);
    }
}

enum class MixerInput { TextAndMeter, Mouse, TouchScreen, TouchPad };
Q_DECLARE_METATYPE(MixerInput)

static void exerciseWorkspaceMixerGestures(AppContext *context, bool master, MixerInput input) {
    const auto touch = input != MixerInput::Mouse;
    const auto nativeTrackpad = input == MixerInput::TouchPad;
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto commandContext = [&] {
        return Automation::CommandContext{.expected = runtime.documentVersion(),
                                          .source = Automation::InvocationSource::Test};
    };
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    for (int i = 0; i < 18; ++i) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Channel %1").arg(i + 1);
        document.tracks.append(draft);
    }
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), document));
    QVERIFY(host.window->showBottomPanelPage(QStringLiteral("MixConsole")));
    auto *mix = host.window->findChild<MixConsoleView *>();
    QVERIFY(mix);
    QVERIFY(mix->quickContent());

    auto *model = mix->mixModel();
    auto *channel = master ? model->master() : model->channelAt(0);
    auto *track = context->m_appModel->tracks().first();
    auto *audio = AudioContext::instance();
    QVERIFY(audio && audio->getContextFromTrack(track));
    auto *mixer =
        master ? audio->masterControlMixer() : audio->getContextFromTrack(track)->controlMixer();
    QVERIFY(mixer);
    const auto stripFor = [&](ChannelView *target) {
        return TestSupport::findQuickItem(mix->quickContent(), [target](QQuickItem *i) {
            return i->property("channel").value<ChannelView *>() == target &&
                   (i->objectName() == QStringLiteral("masterChannel") ||
                    i->objectName() == QStringLiteral("mixChannel"));
        });
    };
    QTRY_VERIFY(stripFor(channel));
    auto *pan = qobject_cast<MixerSliderItem *>(
        TestSupport::findQuickItem(stripFor(channel), [](QQuickItem *i) {
            return i->objectName() == QStringLiteral("panSlider");
        }));
    QVERIFY(pan && pan->isVisible());
    auto *window = host.window.get();
    const auto windowPoint = [&](QQuickItem *item, QPointF pos) {
        return window->mapFromGlobal(item->mapToGlobal(pos)).toPoint();
    };
    const auto start = windowPoint(pan, pan->boundingRect().center());
    const auto end = start + QPoint(16, 0);
    const auto truePan = [&] {
        return master ? context->m_appModel->masterControl().pan() : track->control().pan();
    };
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto initial = truePan();
    const auto other = master ? track->control().pan() : context->m_appModel->masterControl().pan();
    auto *device = QTest::createTouchDevice(nativeTrackpad ? QInputDevice::DeviceType::TouchPad
                                                          : QInputDevice::DeviceType::TouchScreen);
    auto gesture = QTest::touchEvent(window, device, false);
    const auto press = [&] {
        if (touch)
            gesture.press(0, start).commit();
        else
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
    };
    const auto move = [&] {
        if (touch)
            gesture.move(0, end).commit();
        else
            QTest::mouseMove(window, end);
    };
    const auto release = [&] {
        if (touch)
            gesture.release(0, end).commit();
        else
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, end);
    };
    for (bool cancel : {true, false}) {
        press();
        QTRY_VERIFY(pan->isPressed());
        const auto cleanup = qScopeGuard([&] {
            if (pan->isPressed())
                release();
        });
        move();
        QTRY_VERIFY(pan->sliderPosition() > initial);
        const auto preview = pan->sliderPosition();
        QCOMPARE(truePan(), initial);
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(qAbs(mixer->pan() - preview) < 0.0001);
        if (cancel) {
            if (touch) {
                QTouchEvent interrupted(QEvent::TouchCancel, device);
                QApplication::sendEvent(window, &interrupted);
            } else {
                QTest::keyClick(window, Qt::Key_Escape);
            }
        }
        release();
        QTRY_VERIFY(!pan->isPressed());
        QCOMPARE(truePan(), cancel ? initial : preview);
        QVERIFY(qAbs(mixer->pan() - truePan()) < 0.0001);
        QCOMPARE(runtime.documentVersion().revision, before.revision + (cancel ? 0 : 1));
    }
    QCOMPARE(master ? track->control().pan() : context->m_appModel->masterControl().pan(), other);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(truePan(), initial);
    QVERIFY(!historyManager->canUndo());

#if QT_CONFIG(accessibility)
    auto *accessible = QAccessible::queryAccessibleInterface(pan);
    QVERIFY(accessible && accessible->valueInterface());
    QCOMPARE(accessible->role(), QAccessible::Slider);
    auto *values = accessible->valueInterface();
    QCOMPARE(values->minimumValue().toDouble(), -1.);
    QCOMPARE(values->maximumValue().toDouble(), 1.);
    QCOMPARE(values->minimumStepSize().toDouble(), 0.1);
    values->setCurrentValue(-0.3);
    QCOMPARE(truePan(), -0.3);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(truePan(), initial);
#endif
    if (!master) {
        auto *trackStrip = stripFor(channel);
        for (bool mute : {true, false}) {
            const auto name = mute ? QStringLiteral("btnMute") : QStringLiteral("btnSolo");
            auto *button = TestSupport::findQuickItem(
                trackStrip, [&name](QQuickItem *i) { return i->objectName() == name; });
            QVERIFY(button && button->isVisible());
            const auto old = track->control();
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              windowPoint(button, button->boundingRect().center()));
            QCOMPARE(track->control().mute(), mute ? !old.mute() : old.mute());
            QCOMPARE(track->control().solo(), mute ? old.solo() : !old.solo());
            QVERIFY(runtime.history().undo(commandContext()));
            QVERIFY(!historyManager->canUndo());
        }
        const auto atHide = runtime.documentVersion();
        press();
        QTRY_VERIFY(pan->isPressed());
        move();
        QTRY_VERIFY(pan->sliderPosition() > truePan());
        QVERIFY(host.window->showBottomPanelPage(QStringLiteral("ClipEditor")));
        QTRY_VERIFY(!pan->isPressed());
        QCOMPARE(truePan(), initial);
        QVERIFY(qAbs(mixer->pan() - initial) < 0.0001);
        release();
        QVERIFY(host.window->showBottomPanelPage(QStringLiteral("MixConsole")));
        QCOMPARE(runtime.documentVersion(), atHide);
    }

    auto *list = TestSupport::findQuickItem(mix->quickContent(), [](QQuickItem *i) {
        return i->objectName() == QStringLiteral("channelListView");
    });
    auto *masterStrip = stripFor(model->master());
    QVERIFY(list && masterStrip);
    const auto masterAt = masterStrip->mapToScene(QPointF());
    const auto global = list->mapToGlobal({100, 5});
    QWheelEvent wheel(window->mapFromGlobal(global), global, {}, {0, -120}, Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(window, &wheel);
    QTRY_VERIFY_WITH_TIMEOUT(
        qAbs(list->property("contentX").toReal() - list->width() * 0.15) <= 1.0, 2000);
    auto *bar = TestSupport::findQuickItem(mix->quickContent(), [](QQuickItem *item) {
        return item->objectName() == QStringLiteral("mixerScrollBar");
    });
    QVERIFY(bar && bar->isEnabled());
    bar->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(window, Qt::Key_Home);
    QTRY_COMPARE(list->property("contentX").toReal(), 0.0);

    const auto trackBeforeScroll = track->control();
    const auto beforeScroll = runtime.documentVersion();
    const auto at = windowPoint(list, {210, 5});
    gesture.press(1, at).commit();
    gesture.move(1, at - QPoint(35, 0)).commit();
    gesture.move(1, at - QPoint(110, 0)).commit();
    gesture.release(1, at - QPoint(110, 0)).commit();
    QTRY_VERIFY(list->property("contentX").toReal() > 20);
    QCOMPARE(masterStrip->mapToScene(QPointF()), masterAt);

    QCOMPARE(track->control().gain(), trackBeforeScroll.gain());
    QCOMPARE(track->control().pan(), trackBeforeScroll.pan());
    QCOMPARE(runtime.documentVersion(), beforeScroll);

    if (!master) {
        bar->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window, Qt::Key_Home);
        QTRY_COMPARE(list->property("contentX").toReal(), 0.0);
        QTRY_VERIFY(stripFor(channel));
        auto *label = TestSupport::findQuickItem(stripFor(channel), [](QQuickItem *item) {
            return item->objectName() == QStringLiteral("elPan");
        });
        QVERIFY(label);
        const auto at = windowPoint(label, label->boundingRect().center());
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at);
        QTRY_VERIFY(label->window()->activeFocusItem() &&
                    label->window()->activeFocusItem()->objectName() ==
                        QStringLiteral("inlineEditTextField"));
        QTest::keySequence(window, QKeySequence::SelectAll);
        for (const auto key : {Qt::Key_R, Qt::Key_9, Qt::Key_0})
            QTest::keyClick(window, key);
        const auto originalId = track->id();
        const auto originalPan = track->control().pan();
        const auto *neighbor = context->m_appModel->tracks().at(1);
        const auto neighborPan = neighbor->control().pan();
        const auto expected = runtime.documentVersion();
        QVERIFY(
            runtime.project().removeTracks(commandContext(), {Automation::TrackId(originalId)}));
        QCOMPARE(runtime.documentVersion().revision, expected.revision + 1);
        QCOMPARE(context->m_appModel->tracks().first(), neighbor);
        QCOMPARE(neighbor->control().pan(), neighborPan);
        QVERIFY(runtime.history().undo(commandContext()));
        QCOMPARE(context->m_appModel->tracks().first()->id(), originalId);
        QCOMPARE(context->m_appModel->tracks().first()->control().pan(), originalPan);
    }
}

void ApplicationGuiTests::mixerChannelInputsAndLevelsStayScoped_data() {
    QTest::addColumn<bool>("master");
    QTest::addColumn<MixerInput>("mixerInput");
    QTest::newRow("track") << false << MixerInput::TextAndMeter;
    QTest::newRow("master") << true << MixerInput::TextAndMeter;
    QTest::newRow("track-mouse") << false << MixerInput::Mouse;
    QTest::newRow("master-touch") << true << MixerInput::TouchScreen;
    QTest::newRow("master-touchpad") << true << MixerInput::TouchPad;
}

void ApplicationGuiTests::mixerChannelInputsAndLevelsStayScoped() {
    QFETCH(bool, master);
    QFETCH(MixerInput, mixerInput);
    if (mixerInput != MixerInput::TextAndMeter) {
        exerciseWorkspaceMixerGestures(context.get(), master, mixerInput);
        return;
    }

    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Mixer channel");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    QQuickWindow window;
    MixConsoleView console(&window);
    console.attachQuickContent(window.contentItem());
    TestSupport::placeWindowOnScreen(window, {720, 520});
    window.show();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto *scene = &window;
    auto *channels = console.mixModel();
    QVERIFY(console.quickContent() && channels);
    auto *channel = master ? channels->master() : channels->channelAt(0);
    auto *otherChannel = master ? channels->channelAt(0) : channels->master();
    QVERIFY(channel && otherChannel);
    const auto stripFor = [&](const ChannelView *target) {
        return TestSupport::findQuickItem(console.quickContent(), [target](QQuickItem *item) {
            return item->property("channel").value<ChannelView *>() == target &&
                   (item->objectName() == QStringLiteral("mixChannel") ||
                    item->objectName() == QStringLiteral("masterChannel"));
        });
    };
    const auto child = [&](const ChannelView *target, const QString &name) {
        return TestSupport::findQuickItem(stripFor(target), [&name](QQuickItem *item) {
            return item->objectName() == name;
        });
    };
    if (!master) {
        Automation::TrackDraftDto neighbor;
        neighbor.name = QStringLiteral("Neighbor channel");
        QVERIFY(runtime.project().insertTrack(commandContext(), 1, neighbor));
        auto *neighborChannel = channels->channelAt(1);
        QVERIFY(neighborChannel && neighborChannel != channel);
        const auto moved =
            runtime.project().moveTrack(commandContext(), Automation::TrackId(track->id()), 2);
        QVERIFY(moved && moved.get().changed);
        QCOMPARE(context->m_appModel->tracks().last(), track);
        const auto indexText = [&](ChannelView *current) {
            auto *label = child(current, QStringLiteral("lbIndex"));
            return label ? label->property("text").toString() : QString{};
        };
        QTRY_COMPARE(indexText(channel), QLocale().toString(2));
        QTRY_COMPARE(indexText(neighborChannel), QLocale().toString(1));
        QVERIFY(runtime.history().undo(commandContext()));
        QTRY_COMPARE(indexText(channel), QLocale().toString(1));
        QTRY_COMPARE(indexText(neighborChannel), QLocale().toString(2));
        QVERIFY(runtime.history().redo(commandContext()));
        QTRY_COMPARE(indexText(channel), QLocale().toString(2));
    }
    QTRY_VERIFY(stripFor(channel));
    auto *gain = child(channel, QStringLiteral("elGain"));
    auto *pan = child(channel, QStringLiteral("elPan"));
    QVERIFY(gain && pan && gain->isVisible() && pan->isVisible());
    const auto control = [&] {
        return master ? context->m_appModel->masterControl() : track->control();
    };
    const auto initial = control();
    const auto other = master ? track->control() : context->m_appModel->masterControl();
    const auto enter = [&](QQuickItem *label, const QString &value, Qt::Key finish = Qt::Key_Return) {
        const auto center = TestSupport::quickCenter(label);
        QTest::mouseDClick(scene, Qt::LeftButton, Qt::NoModifier, center);
        QTest::mouseRelease(scene, Qt::LeftButton, Qt::NoModifier, center);
        QTRY_VERIFY(scene->activeFocusItem() &&
                    scene->activeFocusItem()->objectName() == QStringLiteral("inlineEditTextField"));
        auto *input = scene->activeFocusItem();
        QTest::keySequence(scene, QKeySequence::SelectAll);
        QInputMethodEvent textInput;
        textInput.setCommitString(value);
        QApplication::sendEvent(input, &textInput);
        QTest::keyClick(scene, finish);
    };
    historyManager->reset();
    const auto before = runtime.documentVersion();
    enter(gain, QLocale().toString(-6.0, 'f', 1));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(control().gain(), -6.0);
    QCOMPARE(gain->property("text").toString(), QLocale().toString(-6.0, 'f', 1));
    const auto *gainEdit = historyManager->nextUndoEntry();
    enter(gain, QStringLiteral("invalid"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(control().gain(), -6.0);
    QCOMPARE(gain->property("text").toString(), QLocale().toString(-6.0, 'f', 1));
    QCOMPARE(historyManager->nextUndoEntry(), gainEdit);
    enter(gain, QLocale().toString(-12.0, 'f', 1), Qt::Key_Escape);
    QCOMPARE(control().gain(), -6.0);
    QCOMPARE(historyManager->nextUndoEntry(), gainEdit);
    enter(gain, QStringLiteral("-∞"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(control().gain(), -54.0);
    QCOMPARE(gain->property("text").toString(), QStringLiteral("-∞"));
    enter(gain, QLocale().toString(-6.0, 'f', 1));
    QCOMPARE(control().gain(), -6.0);
    enter(pan, QLocale().toString(-100));
    QCOMPARE(control().pan(), -1.0);
    QCOMPARE(pan->property("text").toString(), QStringLiteral("L100"));
    enter(pan, QLocale().toString(100));
    QCOMPARE(control().pan(), 1.0);
    QCOMPARE(pan->property("text").toString(), QStringLiteral("R100"));
    enter(pan, QStringLiteral("L25"));
    QCOMPARE(control().pan(), -0.25);
    QCOMPARE(pan->property("text").toString(), QStringLiteral("L25"));
    enter(pan, QStringLiteral("R40"));
    QCOMPARE(control().pan(), 0.4);
    QCOMPARE(pan->property("text").toString(), QStringLiteral("R40"));
    enter(pan, QStringLiteral("C"));
    QCOMPARE(control().pan(), 0.0);
    enter(pan, QLocale().toString(-10));
    QCOMPARE(control().pan(), -0.1);
    QCOMPARE(pan->property("text").toString(), QStringLiteral("L10"));
    const auto applied = runtime.documentVersion();
    QCOMPARE(applied.revision, before.revision + 9);
    const auto *panEdit = historyManager->nextUndoEntry();
    enter(pan, QStringLiteral("invalid"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), applied);
    QCOMPARE(historyManager->nextUndoEntry(), panEdit);
    QCOMPARE(control().pan(), -0.1);
    QCOMPARE(pan->property("text").toString(), QStringLiteral("L10"));
    for (int i = 0; i < 9; ++i)
        QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(!historyManager->canUndo());
    QCOMPARE(control().gain(), initial.gain());
    QCOMPARE(control().pan(), initial.pan());
    QCOMPARE(channel->control().gain(), initial.gain());
    QCOMPARE(channel->control().pan(), initial.pan());
    const auto untouched = master ? track->control() : context->m_appModel->masterControl();
    QCOMPARE(untouched.gain(), other.gain());
    QCOMPARE(untouched.pan(), other.pan());

    const auto beforeMeterInput = runtime.documentVersion();
    auto *meter = qobject_cast<LevelMeterItem *>(child(channel, QStringLiteral("levelMeter")));
    QVERIFY(meter);
    auto *levels = meter->viewModel();
    auto *otherLevels = otherChannel->levels();
    auto *peakLabel = child(channel, QStringLiteral("lbPeakLevel"));
    QVERIFY(levels && otherLevels && peakLabel);
    levels->setLevels(3, 6);
    otherLevels->setLevels(3, 3);
    QVERIFY(levels->clippedL() && levels->clippedR());
    QVERIFY(otherLevels->clippedL() && otherLevels->clippedR());
    QCOMPARE(peakLabel->property("text").toString(), QStringLiteral("+") + QLocale().toString(6.0, 'f', 1));
    QTRY_VERIFY(levels->displayedPeakL() > 0.01 && levels->displayedPeakR() > 0.01);
    QVERIFY(meter->property("showValueWhenHover").toBool());
    class MeterPointer final : public QObject {
    public:
        std::optional<QPointF> position;
        bool eventFilter(QObject *, QEvent *event) override {
            if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove)
                position = static_cast<QHoverEvent *>(event)->position();
            else if (event->type() == QEvent::HoverLeave)
                position.reset();
            return false;
        }
    } pointer;
    meter->installEventFilter(&pointer);
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    const auto hoverMeter = [&](QPoint position) {
        const auto scenePoint = meter->mapToScene(position).toPoint();
        QVERIFY(QRect(QPoint(), scene->size()).contains(scenePoint));
        const auto global = scene->mapToGlobal(scenePoint);
        QVERIFY(scene->screen()->availableGeometry().contains(global));
        TestSupport::hoverWindowAtGlobal(*scene, global);
        QTRY_VERIFY2(
            pointer.position && QLineF(*pointer.position, position).length() <= 2,
            qPrintable(QStringLiteral(
                "Expected hover at meter %1 (scene %2, screen %3). Received %4.")
                           .arg(QDebug::toString(position), QDebug::toString(scenePoint),
                                QDebug::toString(global),
                                pointer.position ? QDebug::toString(*pointer.position)
                                                 : QStringLiteral("no meter event"))));
    };
    const QPoint outsideMeter(1, 1);
    TestSupport::hoverWindowAtGlobal(*scene, scene->mapToGlobal(outsideMeter));
    QTRY_VERIFY(!pointer.position);
    // The readout reaches the left margin, outside the independently animated peak holds.
    const auto readoutMargin = [&] {
        const auto frame = scene->grabWindow();
        if (frame.isNull() || scene->size().isEmpty())
            return QImage{};
        const QRectF margin = meter->mapRectToScene(
            QRectF(1, 0, meter->padding() - 3, meter->height()));
        const QTransform scale = QTransform::fromScale(
            qreal(frame.width()) / scene->width(), qreal(frame.height()) / scene->height());
        const QRect pixels = scale.mapRect(margin).toAlignedRect();
        return frame.rect().contains(pixels) ? frame.copy(pixels) : QImage{};
    };
    const auto withoutReadout = readoutMargin();
    QVERIFY(!withoutReadout.isNull());
    const int halfHeight = withoutReadout.height() / 2;
    const QRect upperHalf(0, 0, withoutReadout.width(), halfHeight);
    const QRect lowerHalf(0, halfHeight, withoutReadout.width(), withoutReadout.height() - halfHeight);
    const auto showsReadoutIn = [&](const QRect &active, const QRect &inactive) {
        const auto frame = readoutMargin();
        return frame.size() == withoutReadout.size() &&
               frame.copy(active) != withoutReadout.copy(active) &&
               frame.copy(inactive) == withoutReadout.copy(inactive);
    };
    const QPoint upper(meter->width() / 2, meter->height() / 3);
    const QPoint lower(meter->width() / 2, meter->height() * 2 / 3);
    hoverMeter(upper);
    QTRY_VERIFY2(showsReadoutIn(upperHalf, lowerHalf),
                 "The presented meter must display the upper dB readout");
    hoverMeter(lower);
    QTRY_VERIFY2(showsReadoutIn(lowerHalf, upperHalf),
                 "The lower dB readout must replace the upper dB readout");
    const QPoint indicator(upper.x(), qRound(meter->padding() + meter->clipIndicatorLength() / 2));
    hoverMeter(indicator);
    QTRY_COMPARE(readoutMargin(), withoutReadout);
    hoverMeter(upper);
    QTRY_VERIFY(showsReadoutIn(upperHalf, lowerHalf));
    TestSupport::hoverWindowAtGlobal(*scene, scene->mapToGlobal(outsideMeter));
    QTRY_VERIFY(!pointer.position);
    QTRY_COMPARE(readoutMargin(), withoutReadout);
    QVERIFY(levels->clippedL() && levels->clippedR());
    TestSupport::trackMouseClick(meter, Qt::LeftButton, Qt::NoModifier, indicator);
    QVERIFY(!levels->clippedL() && !levels->clippedR());
    QVERIFY(otherLevels->clippedL() && otherLevels->clippedR());
    QCOMPARE(runtime.documentVersion(), beforeMeterInput);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackHeaderAndInfoLaneWheelsKeepTheCanvasAligned_data() {
    QTest::addColumn<QString>("origin");
    QTest::newRow("track-header") << QStringLiteral("header");
    QTest::newRow("track-control") << QStringLiteral("control");
    QTest::newRow("track-index") << QStringLiteral("index");
    QTest::newRow("track-meter") << QStringLiteral("level");
    QTest::newRow("tempo-lane") << QStringLiteral("tempo");
    QTest::newRow("time-signature-lane") << QStringLiteral("meter");
}

void ApplicationGuiTests::trackHeaderAndInfoLaneWheelsKeepTheCanvasAligned() {
    QFETCH(QString, origin);
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    for (int index = 0; index < 12; ++index) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Track %1").arg(index + 1);
        QVERIFY(runtime.project().insertTrack(commandContext(), index, draft));
    }
    auto *canvas = editor.findChild<TrackCanvasItem *>();
    auto *headers = editor.findChild<TrackListView *>();
    QVERIFY(canvas && headers);

    editor.resize(1100, 500);
    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive());
    QVERIFY(editor.editor().setViewScale(1.0, 1.0));
    QVERIFY(editor.editor().centerAt(9600, 5));
    const auto headerInput = origin != QStringLiteral("tempo") && origin != QStringLiteral("meter");
    QQuickItem *target = headers->rootObject();
    if (origin == QStringLiteral("tempo"))
        target = editor.findChild<InfoLaneItem *>(QStringLiteral("tempoLaneView"));
    else if (origin == QStringLiteral("meter"))
        target = editor.findChild<InfoLaneItem *>(QStringLiteral("timeSignatureLaneView"));
    QVERIFY(target && target->isVisible());
    historyManager->reset();
    const auto document = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
        auto position = target->boundingRect().center();
        if (origin == QStringLiteral("index"))
            position.setX(12);
        if (origin == QStringLiteral("level"))
            position.setX(target->width() - 6);
        QWheelEvent event(target->mapToScene(position), target->mapToGlobal(position), {}, {0, delta},
                          Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&editor, &event);
    };
    const auto beforeScroll = editor.editor().viewState();
    wheel(-120, Qt::NoModifier);
    QTRY_VERIFY(editor.editor().viewState().centerTrackIndex > beforeScroll.centerTrackIndex);
    QTRY_COMPARE(qRound(headers->scrollOffset()),
                 qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
    QCOMPARE(editor.editor().viewState().verticalScale, beforeScroll.verticalScale);
    const auto beforeScale = editor.editor().viewState();
    const auto rowHeight = headers->rowRect(0).height();
    wheel(120, Qt::AltModifier);
    QTRY_VERIFY(editor.editor().viewState().verticalScale > beforeScale.verticalScale);
    QTRY_VERIFY(headers->rowRect(0).height() > rowHeight);
    QTRY_COMPARE(qRound(headers->scrollOffset()),
                 qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
    if (origin == QStringLiteral("header")) {
        const auto singerHasVisibility = [&](bool visible) {
            const auto *viewport = headers->rootObject();
            const auto center = viewport->boundingRect().center();
            const int index = headers->rowAt(center);
            const auto *row = TestSupport::sidebarRow(headers, index);
            if (!row || !row->contains(row->mapFromItem(viewport, center)))
                return false;
            const auto *singer =
                TestSupport::sidebarControl(headers, index, QStringLiteral("cbSinger"));
            const auto top = row->mapToItem(viewport, QPointF()).y();
            return singer && singer->isVisible() == visible &&
                   qAbs(top - headers->rowRect(index).top()) < 0.5;
        };
        // ListView can lay out the new center row after the canvas has updated its scale.
        QTRY_VERIFY(singerHasVisibility(true));
        wheel(-240, Qt::AltModifier);
        QTRY_VERIFY(editor.editor().viewState().verticalScale < beforeScale.verticalScale);
        QTRY_VERIFY(singerHasVisibility(false));
        QTRY_COMPARE(qRound(headers->scrollOffset()),
                     qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
        wheel(240, Qt::AltModifier);
        QTRY_VERIFY(singerHasVisibility(true));
        QTRY_COMPARE(qRound(headers->scrollOffset()),
                     qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
    }
    if (!headerInput) {
        const auto beforeHorizontalScale = editor.editor().viewState();
        wheel(120, Qt::ControlModifier);
        QTRY_VERIFY(editor.editor().viewState().horizontalScale > beforeHorizontalScale.horizontalScale);
        const auto beforeHorizontalScroll = editor.editor().viewState();
        wheel(-120, Qt::ShiftModifier);
        QTRY_VERIFY(editor.editor().viewState().centerTick > beforeHorizontalScroll.centerTick);
        QCOMPARE(editor.editor().viewState().horizontalScale, beforeHorizontalScroll.horizontalScale);
    }
    QCOMPARE(runtime.documentVersion(), document);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::quickTrackAndMixerFollowInterfaceFontChanges() {
    TestSupport::TrackEditorWindow tracks;
    QQuickWindow mixWindow;
    MixConsoleView mix(&mixWindow);
    mix.attachQuickContent(mixWindow.contentItem());
    const auto original = QApplication::font();
    const auto restoreFont = qScopeGuard([&] { QApplication::setFont(original); });
    auto enlarged = original;
    enlarged.setPixelSize(qMax(original.pixelSize(), 13) + 4);
    QApplication::setFont(enlarged);

    auto &editor = tracks.editor();
    for (const auto *control : {editor.trackList()->rootObject(),
                                editor.trackListHeader()->rootObject(), mix.quickContent()}) {
        QVERIFY(control);
        QCOMPARE(control->property("controlFont").value<QFont>().pixelSize(), enlarged.pixelSize());
    }
    QCOMPARE(editor.canvas()->canvasFont().pixelSize(), enlarged.pixelSize());
}

void ApplicationGuiTests::mountedTrackPresentationKeepsInputAndViewport() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    QQuickWindow scene;
    ObjectContext::bind(&scene);
    auto *sceneItem = scene.contentItem();
    TrackEditorView editor(&scene);
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    for (int index = 0; index < 10; ++index) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Track %1").arg(index + 1);
        QVERIFY(runtime.project().insertTrack(commandContext(), index, draft));
    }

    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        scene.resize(1000, 530);
    else
        TestSupport::placeWindowOnScreen(scene, {1000, 530});
    scene.show();
    scene.requestActivate();
    QTRY_VERIFY(scene.isActive());
    auto *firstSlot = new QQuickItem(sceneItem);
    firstSlot->setPosition({30, 22});
    firstSlot->setSize({scene.width() - 60.0, scene.height() - 44.0});
    auto *const presentation = editor.quickContent();
    auto *const canvas = editor.canvas();
    auto *const sidebarHost = editor.findChild<TrackListView *>();
    QVERIFY(presentation && canvas && sidebarHost);
    auto *const sidebar = sidebarHost->rootObject();
    QVERIFY(sidebar);
    auto *const track = context->m_appModel->tracks().first();
    historyManager->reset();
    editor.attachQuickPresentation(firstSlot);
    QTRY_COMPARE(canvas->window(), &scene);
    QCOMPARE(sidebar->window(), &scene);
    QVERIFY(editor.panelVisible() && editor.focusEditor());
    QTRY_VERIFY(canvas->hasActiveFocus());

    auto *header = editor.findChild<TrackListHeaderView *>();
    auto *timeline = editor.findChild<TimelineItem *>(QStringLiteral("tracksTimelineView"));
    QVERIFY(header && header->rootObject() && timeline);
    const auto initialSidebarWidth = sidebar->width();
    const auto initialCanvasWidth = canvas->width();
    const auto dragSplitter = [&](int offset) {
        const auto split = sidebar->mapToScene({sidebar->width(), sidebar->height() / 2.0});
        const auto start = split.toPoint();
        QTest::mousePress(&scene, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(&scene, start + QPoint(offset, 0));
        QTest::mouseRelease(&scene, Qt::LeftButton, Qt::NoModifier,
                            start + QPoint(offset, 0));
    };
    dragSplitter(80);
    QTRY_COMPARE(sidebar->width(), initialSidebarWidth + 80);
    QCOMPARE(canvas->width(), initialCanvasWidth - 80);
    QCOMPARE(header->rootObject()->width(), sidebar->width());
    QCOMPARE(timeline->width(), canvas->width());
    dragSplitter(-80);
    QTRY_COMPARE(sidebar->width(), initialSidebarWidth);

    QQuickItem *mute = nullptr;
    QTRY_VERIFY((mute = TestSupport::sidebarControl(sidebarHost, 0, QStringLiteral("btnMute"))));
    TestSupport::trackMouseClick(mute, Qt::LeftButton, Qt::NoModifier, mute->boundingRect().center());
    QTRY_VERIFY(track->control().mute());
    QVERIFY(runtime.history().undo(commandContext()));
    QTRY_VERIFY(!track->control().mute());

    auto *grip = TestSupport::findQuickItem(sidebar, [](QQuickItem *item) {
        return item->objectName() == QStringLiteral("trackGrip");
    });
    QVERIFY(grip);
    const auto start = grip->mapToScene({10, sidebarHost->rowRect(0).center().y()}).toPoint();
    const auto stop = grip->mapToScene({10, sidebarHost->rowRect(2).bottom() - 4}).toPoint();
    auto *native = &scene;
    QCOMPARE(context->m_appModel->tracks().first(), track);
    auto *preview = sidebar->findChild<QQuickWindow *>(QStringLiteral("trackDragPreview"));
    auto *previewItem = sidebar->findChild<QQuickItem *>(QStringLiteral("trackDragPreviewItem"));
    QVERIFY(preview && previewItem);
    bool dragging = true;
    const auto finishDrag = qScopeGuard([&] {
        if (dragging)
            QTest::mouseRelease(native, Qt::LeftButton, Qt::NoModifier, stop);
    });
    QTest::mousePress(native, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(native, stop);
    QTRY_VERIFY(preview->isVisible() || previewItem->isVisible());
    QCOMPARE(QGuiApplication::focusWindow(), native);
    QImage thumbnail;
    if (preview->isVisible()) {
        QTRY_VERIFY(preview->isExposed());
        QCOMPARE(preview->transientParent(), native);
        QCOMPARE(preview->width(), qRound(sidebar->width()));
        thumbnail = preview->grabWindow();
    } else {
        QCOMPARE(previewItem->window(), native);
        QCOMPARE(previewItem->width(), sidebar->width());
        const auto rendered = previewItem->grabToImage();
        QVERIFY(rendered);
        QTRY_VERIFY(!rendered->image().isNull());
        thumbnail = rendered->image();
    }
    QVERIFY(!thumbnail.isNull());
    const QPoint center(thumbnail.width() / 2, thumbnail.height() / 2);
    for (const int y : {thumbnail.height() / 4, center.y(), thumbnail.height() * 3 / 4}) {
        QVERIFY2(thumbnail.pixelColor(center.x(), y).alpha() > 0,
                 "The reorder preview must show both halves of the track");
    }
    // The track's color strip should be present in the preview image.
    QVERIFY(thumbnail.pixelColor(thumbnail.width() / 32, center.y()) !=
            thumbnail.pixelColor(center));
    QTest::mouseRelease(native, Qt::LeftButton, Qt::NoModifier, stop);
    dragging = false;
    QTRY_VERIFY(!preview->isVisible() && !previewItem->isVisible());
    QTRY_COMPARE(context->m_appModel->tracks().at(2), track);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(context->m_appModel->tracks().first(), track);

    const auto beforeScroll = editor.viewState().centerTrackIndex;
    const auto at = TestSupport::quickCenter(sidebar);
    QWheelEvent wheel(at, scene.mapToGlobal(at), {}, {0, -120}, Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(&scene, &wheel);
    QTRY_VERIFY(editor.viewState().centerTrackIndex > beforeScroll);
    QTRY_COMPARE(qRound(sidebarHost->scrollOffset()), qRound(canvas->scrollOffset().y()));
    const auto beforeScale = editor.viewState().verticalScale;
    QWheelEvent zoom(at, scene.mapToGlobal(at), {}, {0, 120}, Qt::NoButton, Qt::AltModifier,
                     Qt::NoScrollPhase, false);
    QApplication::sendEvent(&scene, &zoom);
    QTRY_VERIFY(editor.viewState().verticalScale > beforeScale);
    QTRY_COMPARE(qRound(sidebarHost->scrollOffset()), qRound(canvas->scrollOffset().y()));

    const auto beforeHide = editor.viewState();
    firstSlot->setVisible(false);
    QTRY_VERIFY(!editor.panelVisible());
    QVERIFY(!editor.focusEditor());
    firstSlot->setVisible(true);
    QTRY_VERIFY(editor.panelVisible());
    QCOMPARE(editor.viewState(), beforeHide);
    QVERIFY(editor.focusEditor());

    const auto beforeResize = canvas->width();
    firstSlot->setWidth(firstSlot->width() - 100);
    QTRY_COMPARE(canvas->width(), beforeResize - 100);
    auto *secondSlot = new QQuickItem(sceneItem);
    secondSlot->setSize(firstSlot->size() + QSizeF(50, 0));
    editor.attachQuickPresentation(secondSlot);
    QCOMPARE(editor.quickContent(), presentation);
    QCOMPARE(presentation->parentItem(), secondSlot);
    QTRY_COMPARE(canvas->width(), beforeResize - 50);
    delete secondSlot;
    QCOMPARE(editor.quickContent(), presentation);
    QVERIFY(!editor.panelVisible());
    QCOMPARE(canvas->window(), nullptr);
    QCOMPARE(sidebar->window(), nullptr);
}

void ApplicationGuiTests::trackHeaderLaneMenuTogglesBothLanes() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    editor.resize(1100, 500);
    editor.show();
    QTRY_VERIFY(editor.isVisible());

    auto *header = editor.findChild<TrackListHeaderView *>();
    QVERIFY(header);
    QVERIFY(header->rootObject());
    auto *menuButton = header->rootObject()->findChild<QQuickItem *>(QStringLiteral("btnLaneOptions"));
    auto *menu = header->rootObject()->findChild<QObject *>(QStringLiteral("laneVisibilityMenu"));
    QVERIFY(menuButton && menu);
    QTRY_VERIFY(!header->rootObject()->size().isEmpty());
    const auto buttonPoint = menuButton->mapToScene(menuButton->boundingRect().center()).toPoint();
    QTest::mouseClick(header->rootObject()->window(), Qt::LeftButton, Qt::NoModifier, buttonPoint);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *firstChoice = menu->findChild<QQuickItem *>(QStringLiteral("menu_actionTimeLane"));
    QVERIFY(firstChoice && firstChoice->window());
    QTest::keyClick(firstChoice->window(), Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());

    auto *tempoAction = header->findChild<QAction *>(QStringLiteral("actionTempoLane"));
    auto *meterAction = header->findChild<QAction *>(QStringLiteral("actionTimeSignatureLane"));
    auto *timeAction = header->findChild<QAction *>(QStringLiteral("actionTimeLane"));
    QVERIFY(tempoAction && meterAction && timeAction);
    QVERIFY(tempoAction->isChecked() && meterAction->isChecked());
    // The seconds axis is a per-window toggle like the other two lanes: it
    // starts hidden here and does not share state with the piano roll.
    QVERIFY(!timeAction->isChecked());
    QVERIFY(header->tempoLaneVisible() && header->timeSignatureLaneVisible());
    QVERIFY(!header->timeLaneVisible());

    auto *tempoLane = editor.findChild<InfoLaneItem *>(QStringLiteral("tempoLaneView"));
    auto *tempoHeader = editor.findChild<InfoLaneItem *>(QStringLiteral("tempoLaneHeaderView"));
    auto *meterLane = editor.findChild<InfoLaneItem *>(QStringLiteral("timeSignatureLaneView"));
    auto *meterHeader = editor.findChild<InfoLaneItem *>(QStringLiteral("timeSignatureLaneHeaderView"));
    auto *timeLane = editor.findChild<InfoLaneItem *>(QStringLiteral("timeAxisLaneView"));
    auto *timeHeader = editor.findChild<InfoLaneItem *>(QStringLiteral("timeLaneHeaderView"));
    QVERIFY(tempoLane && tempoHeader && meterLane && meterHeader && timeLane && timeHeader);
    QVERIFY(tempoLane->isVisible() && tempoHeader->isVisible());
    QVERIFY(meterLane->isVisible() && meterHeader->isVisible());
    QVERIFY(!timeLane->isVisible() && !timeHeader->isVisible());

    tempoAction->trigger();
    QVERIFY(!tempoAction->isChecked() && meterAction->isChecked());
    QVERIFY(!tempoLane->isVisible() && !tempoHeader->isVisible());
    QVERIFY(meterLane->isVisible() && meterHeader->isVisible());
    QVERIFY(!header->tempoLaneVisible() && header->timeSignatureLaneVisible());

    meterAction->trigger();
    QVERIFY(!meterAction->isChecked());
    QVERIFY(!meterLane->isVisible() && !meterHeader->isVisible());

    // The track editor's menu owns only its own window: toggling it here must
    // not touch the piano roll's appearance option.
    const auto pianoRollTimeLane = appOptions->appearance()->showTimeLane;
    timeAction->trigger();
    QVERIFY(timeAction->isChecked());
    QVERIFY(timeLane->isVisible() && timeHeader->isVisible());
    QCOMPARE(appOptions->appearance()->showTimeLane, pianoRollTimeLane);
    timeAction->trigger();
    QVERIFY(!timeAction->isChecked());
    QVERIFY(!timeLane->isVisible() && !timeHeader->isVisible());
    QCOMPARE(appOptions->appearance()->showTimeLane, pianoRollTimeLane);

    tempoAction->trigger();
    meterAction->trigger();
    QVERIFY(tempoAction->isChecked() && meterAction->isChecked());
    QVERIFY(tempoLane->isVisible() && tempoHeader->isVisible());
    QVERIFY(meterLane->isVisible() && meterHeader->isVisible());
    QVERIFY(!timeLane->isVisible());
}

void ApplicationGuiTests::trackHeaderInputsCommitAndUndo() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Original lead");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    auto *headers = editor.findChild<TrackListView *>();
    QVERIFY(headers);
    editor.resize(1100, 500);
    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive() && TestSupport::sidebarRow(headers, 0));
    auto *mute = TestSupport::sidebarControl(headers, 0, QStringLiteral("btnMute"));
    auto *solo = TestSupport::sidebarControl(headers, 0, QStringLiteral("btnSolo"));
    auto *name = TestSupport::sidebarControl(headers, 0, QStringLiteral("leTrackName"));
    QVERIFY(mute && solo && name && name->isVisible());
    historyManager->reset();
    const auto before = runtime.documentVersion();

    const auto originalModel = TestSupport::projectSnapshot(*context->m_appModel);
    auto *sidebar = headers->rootObject();
    auto *canvas = editor.editor().canvas();
    const auto initialWidth = sidebar->width();
    const auto dragBy = [&](int distance) {
        const auto start = sidebar->mapToScene({sidebar->width(), sidebar->height() / 2}).toPoint();
        const auto stop = start + QPoint(distance, 0);
        QTest::mousePress(&editor, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(&editor, stop);
        QTest::mouseRelease(&editor, Qt::LeftButton, Qt::NoModifier, stop);
    };
    dragBy(-editor.width());
    QTRY_VERIFY(sidebar->width() < initialWidth && sidebar->width() > 0);
    const auto narrow = sidebar->width();
    dragBy(-editor.width());
    QCOMPARE(sidebar->width(), narrow);
    QVERIFY(name->isVisible() && canvas->isVisible());
    dragBy(editor.width());
    QTRY_VERIFY(sidebar->width() > initialWidth && canvas->width() > 0);
    const auto wide = sidebar->width();
    dragBy(editor.width());
    QCOMPARE(sidebar->width(), wide);
    dragBy(qRound(initialWidth - wide));
    QTRY_COMPARE(sidebar->width(), initialWidth);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    QVERIFY(!historyManager->canUndo());

    TestSupport::clickSidebarItem(headers, mute);
    QVERIFY(track->control().mute());
    QVERIFY(!track->control().solo());
    TestSupport::clickSidebarItem(headers, solo);
    QVERIFY(track->control().mute() && track->control().solo());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);

    TestSupport::clickSidebarItem(headers, name, true);
    QTRY_VERIFY(headers->rootObject()->window()->activeFocusItem() &&
                headers->rootObject()->window()->activeFocusItem()->objectName() ==
                    QStringLiteral("inlineEditTextField"));
    QTest::keySequence(headers->rootObject()->window(), QKeySequence::SelectAll);
    TestSupport::typeTrackText(*headers->rootObject(), QStringLiteral("Discarded name"));
    QTest::keyClick(headers->rootObject()->window(), Qt::Key_Escape);
    QCOMPARE(track->name(), draft.name);
    QCOMPARE(name->property("text").toString(), draft.name);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);

    TestSupport::clickSidebarItem(headers, name, true);
    QTRY_VERIFY(headers->rootObject()->window()->activeFocusItem() &&
                headers->rootObject()->window()->activeFocusItem()->objectName() ==
                    QStringLiteral("inlineEditTextField"));
    QTest::keySequence(headers->rootObject()->window(), QKeySequence::SelectAll);
    TestSupport::typeTrackText(*headers->rootObject(), QStringLiteral("Edited lead"));
    QTest::keyClick(headers->rootObject()->window(), Qt::Key_Return);
    QCOMPARE(track->name(), QStringLiteral("Edited lead"));
    QCOMPARE(name->property("text").toString(), track->name());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 3);
    QVERIFY(track->control().mute() && track->control().solo());

    historyManager->undo();
    QCOMPARE(track->name(), draft.name);
    QCOMPARE(name->property("text").toString(), draft.name);
    historyManager->undo();
    QVERIFY(track->control().mute());
    QVERIFY(!track->control().solo());
    QVERIFY(mute->property("active").toBool() && !solo->property("active").toBool());
    historyManager->undo();
    QVERIFY(!track->control().mute() && !track->control().solo());
    QVERIFY(!mute->property("active").toBool() && !solo->property("active").toBool());
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QVERIFY(track->control().mute() && mute->property("active").toBool());

    auto *header = editor.findChild<TrackListHeaderView *>();
    QVERIFY(header && header->rootObject());
    auto *newTrack = header->rootObject()->findChild<QQuickItem *>(QStringLiteral("btnNewTrack"));
    QVERIFY(newTrack && newTrack->isVisible() && headers);
    const auto beforeAppend = runtime.documentVersion();
    const auto modelBeforeAppend = TestSupport::projectSnapshot(*context->m_appModel);
    QTest::mouseClick(header->rootObject()->window(), Qt::LeftButton, Qt::NoModifier,
                      newTrack->mapToScene(newTrack->boundingRect().center()).toPoint());
    QCOMPARE(context->m_appModel->tracks().size(), 2);
    QCOMPARE(context->m_appModel->tracks().first(), track);
    const auto *appended = context->m_appModel->tracks().last();
    const auto appendedId = appended->id();
    QCOMPARE(appended->name(), TrackController::tr("New Track"));
    QCOMPARE(runtime.documentVersion().revision, beforeAppend.revision + 1);
    QCOMPARE(runtime.documentVersion().documentId, beforeAppend.documentId);
    QTRY_COMPARE(headers->trackCount(), 2);
    auto *appendedControls = headers->trackAt(1);
    QVERIFY(appendedControls);
    QCOMPARE(appendedControls->name(), appended->name());
    QCOMPARE(headers->trackModel()->indexOf(appendedControls), 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QTRY_COMPARE(headers->trackCount(), 1);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), modelBeforeAppend);
    QVERIFY(runtime.history().redo(commandContext()));
    QTRY_COMPARE(headers->trackCount(), 2);
    QCOMPARE(context->m_appModel->tracks().last()->id(), appendedId);
}

void ApplicationGuiTests::trackColorMenuPreviewsAndCommits_data() {
    QTest::addColumn<bool>("commit");
    QTest::newRow("escape-restores-preview") << false;
    QTest::newRow("click-commits-color") << true;
}

void ApplicationGuiTests::trackColorMenuPreviewsAndCommits() {
    QFETCH(bool, commit);
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Color preview");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    auto *controls = editor.findChild<TrackListView *>();
    QVERIFY(controls);
    editor.resize(1100, 500);
    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive() && controls->rootObject()->isVisible());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto originalColor = track->colorIndex();
    const int chosenColor = originalColor == 1 ? 2 : 1;
    const QPoint menuPoint(48, 16);
    TestSupport::trackMouseClick(controls->rootObject(), Qt::RightButton, Qt::NoModifier, menuPoint);
    QTRY_VERIFY(TestSupport::popupControl({}, TrackControlView::tr("Track color")));
    auto *colorAction = TestSupport::popupControl({}, TrackControlView::tr("Track color"));
    TestSupport::clickPopupControl(colorAction);
    const auto swatchName = QStringLiteral("trackColor%1").arg(chosenColor);
    QTRY_VERIFY(TestSupport::popupControl(swatchName));
    auto *swatch = TestSupport::popupControl(swatchName);
    QTest::mouseMove(swatch->window(), TestSupport::quickCenter(swatch));
    QTRY_COMPARE(track->colorIndex(), chosenColor);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    if (commit) {
        TestSupport::clickPopupControl(swatch);
    } else {
        QTest::keyClick(swatch->window(), Qt::Key_Escape);
        QTRY_VERIFY(!TestSupport::popupControl(swatchName));
        QTest::keyClick(colorAction->window(), Qt::Key_Escape);
    }
    QCOMPARE(track->colorIndex(), commit ? chosenColor : originalColor);
    if (commit) {
        QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        historyManager->undo();
        QCOMPARE(track->colorIndex(), originalColor);
        QVERIFY(!historyManager->canUndo());
        historyManager->redo();
        QCOMPARE(track->colorIndex(), chosenColor);
    } else {
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
    }
}

void ApplicationGuiTests::trackAppendSlotRemainsTheLastRow() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    editor.resize(1100, 500);
    editor.show();
    QTRY_VERIFY(editor.isVisible());
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Lead");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));

    auto *list = editor.findChild<TrackListView *>();
    QVERIFY(list);
    QTRY_VERIFY(!list->rootObject()->size().isEmpty());
    const auto assertAppendRowLast = [list] {
        const auto slot = list->rowRect(list->trackCount());
        QVERIFY(slot.isValid());
        QVERIFY(!list->trackAt(list->trackCount()));
        QTRY_COMPARE(list->rowAt(slot.center()), list->trackCount());
        TestSupport::trackMouseClick(list->rootObject(), Qt::LeftButton, Qt::NoModifier, slot.center().toPoint());
        QVERIFY(list->currentRow() < list->trackCount());
    };
    QCOMPARE(list->trackCount(), 1);
    assertAppendRowLast();

    // Inserting above the end keeps the placeholder in place.
    draft.name = QStringLiteral("Harmony");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    QTRY_COMPARE(list->trackCount(), 2);
    assertAppendRowLast();

    QVERIFY(runtime.history().undo(commandContext()));
    QTRY_COMPARE(list->trackCount(), 1);
    assertAppendRowLast();
}
