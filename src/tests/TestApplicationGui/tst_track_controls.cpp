#include "tst_application_gui.h"
#include "UI/Views/Common/EditorScrollBars.h"
#include "UI/Views/Common/TimelineItem.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Audio/AudioContext.h"
#include "UI/Controls/LevelMeterManager.h"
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
#include <QFontMetrics>
#include <QInputMethodEvent>
#include <QLocale>
#include <QContextMenuEvent>
#include <QCursor>
#include <QImage>
#include <QQuickItemGrabResult>
#include <QPixmap>
#include <QKeySequence>
#include <QMouseEvent>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QScreen>
#include <QTimer>
#include <QTouchEvent>
#include <QWindow>
#include <QWheelEvent>
#include <QtMath>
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
    TestSupport::TrackEditorWindow window;
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    for (int row = 0; row < 3; ++row) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Track %1").arg(row + 1);
        draft.colorIndex = row;
        document.tracks.append(draft);
    }
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), document));
    window.resize(900, 500);
    QQuickItem slot(window.contentItem());
    slot.setSize(window.size());
    window.editor().attachQuickPresentation(&slot);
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

    for (const auto phase : {0.0, 0.5}) {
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

    slot.setVisible(false);
    const bool light = themeId == QStringLiteral("lite-light");
    const auto background = light ? QColor(246, 247, 250) : QColor(37, 40, 47);
    const auto foreground = light ? QColor(28, 30, 34) : QColor(238, 240, 248);
    window.setColor(background);
    EditorScrollBars bars(*window.contentItem());
    bars.setMetrics({1350, 750}, {0, 0});
    auto *horizontalBar = bars.horizontalBar();
    auto *verticalBar = bars.verticalBar();
    for (auto *bar : {horizontalBar, verticalBar}) {
        bar->setAnimationEnabled(false);
        bar->setHandleColor(foreground);
        bar->showActivity();
    }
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
            return QPoint(qFloor(position.x() * image.width() / window.width()),
                          qFloor(position.y() * image.height() / window.height()));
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
            image = window.grabWindow();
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
        QCOMPARE(image.pixelColor(physical({window.width() - 8.0, window.height() - 8.0})),
                 background);
    }
}

enum class MixerInput { TextAndMeter, Mouse, TouchScreen, TouchPad };
Q_DECLARE_METATYPE(MixerInput)

static void exerciseWorkspaceMixerGestures(AppContext *context, bool master, MixerInput input) {
    const auto touch = input != MixerInput::Mouse;
    const auto nativeTrackpad = input == MixerInput::TouchPad;
    TestSupport::MainWindowFixture host;
    auto &runtime = *context->m_coreRuntime;
    const auto commandContext = [&] {
        return Automation::CommandContext{.expected = runtime.documentVersion(),
                                          .source = Automation::InvocationSource::Test};
    };
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    const int channelCount = input == MixerInput::TouchScreen ? 18 : (master ? 1 : 2);
    for (int i = 0; i < channelCount; ++i) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Channel %1").arg(i + 1);
        document.tracks.append(draft);
    }
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), document));
    host.show();
    if (QTest::currentTestFailed())
        return;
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
        bool released = false;
        const auto cleanup = qScopeGuard([&] {
            if (!released)
                release();
        });
        QVERIFY(pan->isPressed());
        move();
        if (touch)
            QTRY_VERIFY(pan->sliderPosition() > initial);
        else
            QVERIFY(pan->sliderPosition() > initial);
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
        released = true;
        QVERIFY(!pan->isPressed());
        QCOMPARE(truePan(), cancel ? initial : preview);
        QVERIFY(qAbs(mixer->pan() - truePan()) < 0.0001);
        QCOMPARE(runtime.documentVersion().revision, before.revision + (cancel ? 0 : 1));
    }
    QCOMPARE(master ? track->control().pan() : context->m_appModel->masterControl().pan(), other);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(truePan(), initial);
    QVERIFY(!historyManager->canUndo());

#if QT_CONFIG(accessibility)
    if (!master) {
        auto *accessible = QAccessible::queryAccessibleInterface(pan);
        QVERIFY(accessible && accessible->valueInterface());
        QCOMPARE(accessible->role(), QAccessible::Slider);
        accessible->valueInterface()->setCurrentValue(-0.3);
        QCOMPARE(truePan(), -0.3);
        QVERIFY(runtime.history().undo(commandContext()));
        QCOMPARE(truePan(), initial);
    }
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
        auto releaseAfterHide = qScopeGuard(release);
        move();
        QVERIFY(pan->sliderPosition() > truePan());
        QVERIFY(host.window->showBottomPanelPage(QStringLiteral("ClipEditor")));
        QVERIFY(!pan->isPressed());
        QCOMPARE(truePan(), initial);
        QVERIFY(qAbs(mixer->pan() - initial) < 0.0001);
        release();
        releaseAfterHide.dismiss();
        QVERIFY(host.window->showBottomPanelPage(QStringLiteral("MixConsole")));
        QCOMPARE(runtime.documentVersion(), atHide);
    }

    if (input == MixerInput::TouchScreen) {
        auto *list = TestSupport::findQuickItem(mix->quickContent(), [](QQuickItem *item) {
            return item->objectName() == QStringLiteral("channelListView");
        });
        auto *masterStrip = stripFor(model->master());
        QVERIFY(list && masterStrip);
        const auto masterAt = masterStrip->mapToScene(QPointF());
        const auto beforeScroll = runtime.documentVersion();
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
        QCOMPARE(list->property("contentX").toReal(), 0.0);

        const auto at = windowPoint(list, {210, 5});
        gesture.press(1, at).commit();
        gesture.move(1, at - QPoint(35, 0)).commit();
        gesture.move(1, at - QPoint(110, 0)).commit();
        gesture.release(1, at - QPoint(110, 0)).commit();
        QTRY_VERIFY(list->property("contentX").toReal() > 20);
        QCOMPARE(masterStrip->mapToScene(QPointF()), masterAt);
        QCOMPARE(runtime.documentVersion(), beforeScroll);
    }

    if (!master) {
        auto *arrangement = host.window->findChild<TrackEditorView *>();
        QVERIFY(arrangement);
        {
            const auto original = QApplication::font();
            const auto restoreFont = qScopeGuard([&] { QApplication::setFont(original); });
            auto enlarged = original;
            enlarged.setPixelSize(qMax(original.pixelSize(), 20) + 4);
            QApplication::setFont(enlarged);
            for (const auto *control : {arrangement->trackList()->rootObject(),
                                        arrangement->trackListHeader()->rootObject(),
                                        mix->quickContent()}) {
                QVERIFY(control);
                QCOMPARE(control->property("controlFont").value<QFont>().pixelSize(),
                         enlarged.pixelSize());
            }
            QCOMPARE(arrangement->canvas()->canvasFont().pixelSize(), enlarged.pixelSize());
            auto *trackNumber = TestSupport::findQuickItem(stripFor(channel), [](QQuickItem *item) {
                return item->objectName() == QStringLiteral("lbIndex");
            });
            QVERIFY(trackNumber && trackNumber->isVisible());
            QVERIFY(trackNumber->height() >= QFontMetrics(enlarged).height());
            const auto grab = trackNumber->grabToImage();
            QVERIFY(grab);
            QSignalSpy ready(grab.get(), &QQuickItemGrabResult::ready);
            QVERIFY(!grab->image().isNull() || ready.wait());
            const auto image = grab->image();
            QCOMPARE(image.pixelColor(image.width() / 2, image.height() - 1).alpha(), 0);
        }

        auto *label = TestSupport::findQuickItem(stripFor(channel), [](QQuickItem *item) {
            return item->objectName() == QStringLiteral("elPan");
        });
        QVERIFY(label);
        const auto at = windowPoint(label, label->boundingRect().center());
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at);
        QVERIFY(label->window()->activeFocusItem() &&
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
        QTRY_VERIFY(indexText(channel) == QLocale().toString(2) &&
                    indexText(neighborChannel) == QLocale().toString(1));
        const auto *meters = AppContext::instance<LevelMeterManager>();
        QVERIFY(meters);
        QCOMPARE(channel->levels(), meters->viewModelAt(1));
        QCOMPARE(neighborChannel->levels(), meters->viewModelAt(0));
        QVERIFY(runtime.history().undo(commandContext()));
        QTRY_VERIFY(indexText(channel) == QLocale().toString(1) &&
                    indexText(neighborChannel) == QLocale().toString(2));
        QVERIFY(runtime.history().redo(commandContext()));
        QTRY_COMPARE(indexText(channel), QLocale().toString(2));
    } else {
        QTRY_VERIFY(stripFor(channel));
    }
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
        QTest::mouseMove(scene, center);
        QTest::mouseDClick(scene, Qt::LeftButton, Qt::NoModifier, center);
        QTest::mouseRelease(scene, Qt::LeftButton, Qt::NoModifier, center);
        QTRY_VERIFY2(scene->activeFocusItem() &&
                         scene->activeFocusItem()->objectName() ==
                             QStringLiteral("inlineEditTextField"),
                     qPrintable(QStringLiteral("Open %1 at %2 for input %3")
                                    .arg(label->objectName(), QDebug::toString(center), value)));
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
    if (!master) {
        const auto valid = runtime.documentVersion();
        enter(gain, QStringLiteral("invalid"));
        enter(gain, QLocale().toString(-12.0, 'f', 1), Qt::Key_Escape);
        QCOMPARE(runtime.documentVersion(), valid);
        QCOMPARE(gain->property("text").toString(), QLocale().toString(-6.0, 'f', 1));
        enter(gain, QStringLiteral("-∞"));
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
    }
    enter(pan, QStringLiteral("R40"));
    QCOMPARE(control().pan(), 0.4);
    QCOMPARE(pan->property("text").toString(), QStringLiteral("R40"));
    if (!master) {
        enter(pan, QStringLiteral("C"));
        QCOMPARE(control().pan(), 0.0);
        const auto center = runtime.documentVersion();
        enter(pan, QStringLiteral("invalid"));
        QCOMPARE(runtime.documentVersion(), center);
        QCOMPARE(control().pan(), 0.0);
    }
    const int undoCount = master ? 2 : 8;
    QCOMPARE(runtime.documentVersion().revision, before.revision + undoCount);
    for (int i = 0; i < undoCount; ++i)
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
    const QPoint indicator(qRound(meter->width() / 2),
                           qRound(meter->padding() + meter->clipIndicatorLength() / 2));
    if (!master) {
        const auto previousCursor = QCursor::pos();
        const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
        const auto hoverMeter = [&](QPoint position) {
            const auto global = meter->mapToGlobal(position).toPoint();
            QVERIFY(scene->screen()->availableGeometry().contains(global));
            TestSupport::hoverWindowAtGlobal(*scene, global);
        };
        // Sample the left margin so the peak-hold animation cannot affect the readout.
        const auto margin = meter->mapRectToScene(
            QRectF(1, 0, meter->padding() - 3, meter->height()));
        const auto readoutMargin = [&] { return TestSupport::grabQuickRect(*scene, margin); };
        const auto outsideMeter = scene->mapToGlobal(QPoint(1, 1));
        TestSupport::hoverWindowAtGlobal(*scene, outsideMeter);
        const auto withoutReadout = readoutMargin();
        QVERIFY(!withoutReadout.isNull());
        const int halfHeight = withoutReadout.height() / 2;
        const QRect upperHalf(0, 0, withoutReadout.width(), halfHeight);
        const QRect lowerHalf = withoutReadout.rect().adjusted(0, halfHeight, 0, 0);
        const auto showsReadoutIn = [&](const QRect &active, const QRect &inactive) {
            const auto frame = readoutMargin();
            return frame.size() == withoutReadout.size() &&
                   frame.copy(active) != withoutReadout.copy(active) &&
                   frame.copy(inactive) == withoutReadout.copy(inactive);
        };
        const QPoint upper(indicator.x(), qRound(meter->height() / 3));
        const QPoint lower(indicator.x(), qRound(meter->height() * 2 / 3));
        hoverMeter(upper);
        QTRY_VERIFY(showsReadoutIn(upperHalf, lowerHalf));
        hoverMeter(lower);
        QTRY_VERIFY(showsReadoutIn(lowerHalf, upperHalf));
        hoverMeter(indicator);
        QTRY_COMPARE(readoutMargin(), withoutReadout);
        hoverMeter(upper);
        QTRY_VERIFY(showsReadoutIn(upperHalf, lowerHalf));
        TestSupport::hoverWindowAtGlobal(*scene, outsideMeter);
        QTRY_COMPARE(readoutMargin(), withoutReadout);
    }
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
    QTest::newRow("track-index") << QStringLiteral("index");
    QTest::newRow("track-meter") << QStringLiteral("level");
    QTest::newRow("tempo-lane") << QStringLiteral("tempo");
    QTest::newRow("time-signature-lane") << QStringLiteral("meter");
}

void ApplicationGuiTests::trackHeaderAndInfoLaneWheelsKeepTheCanvasAligned() {
    QFETCH(QString, origin);
    auto &runtime = *context->m_coreRuntime;
    TestSupport::TrackEditorWindow editor;
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    auto documentDraft = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    for (int index = 0; index < 12; ++index) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Track %1").arg(index + 1);
        documentDraft.tracks.append(draft);
    }
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), documentDraft));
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
    const auto aligned = [headers, canvas] {
        return qRound(headers->scrollOffset()) == qRound(canvas->scrollOffset().y());
    };
    wheel(-120, Qt::NoModifier);
    QTRY_VERIFY(editor.editor().viewState().centerTrackIndex > beforeScroll.centerTrackIndex &&
                aligned());
    QCOMPARE(editor.editor().viewState().verticalScale, beforeScroll.verticalScale);
    const auto beforeScale = editor.editor().viewState();
    const auto rowHeight = headers->rowRect(0).height();
    wheel(120, Qt::AltModifier);
    QTRY_VERIFY(editor.editor().viewState().verticalScale > beforeScale.verticalScale &&
                headers->rowRect(0).height() > rowHeight && aligned());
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
        QTRY_VERIFY(editor.editor().viewState().verticalScale < beforeScale.verticalScale &&
                    singerHasVisibility(false) && aligned());
        wheel(240, Qt::AltModifier);
        QTRY_VERIFY(singerHasVisibility(true) && aligned());

        auto &arrangement = editor.editor();
        const auto viewport = arrangement.viewState();
        const auto canvasWidth = canvas->width();
        QQuickItem slot(editor.contentItem());
        slot.setSize(editor.contentItem()->size());
        arrangement.attachQuickPresentation(&slot);
        QVERIFY(arrangement.focusEditor());
        slot.setVisible(false);
        QVERIFY(!arrangement.panelVisible());
        QVERIFY(!arrangement.focusEditor());
        slot.setVisible(true);
        QCOMPARE(arrangement.viewState(), viewport);
        QVERIFY(arrangement.focusEditor());
        slot.setWidth(slot.width() - 100);
        QCOMPARE(canvas->width(), canvasWidth - 100);
        {
            QQuickItem secondSlot(editor.contentItem());
            secondSlot.setSize(slot.size() + QSizeF(50, 0));
            arrangement.attachQuickPresentation(&secondSlot);
            QCOMPARE(canvas->window(), &editor);
            QCOMPARE(headers->rootObject()->window(), &editor);
            QCOMPARE(canvas->width(), canvasWidth - 50);
        }
        QVERIFY(!arrangement.panelVisible());
        QCOMPARE(canvas->window(), nullptr);
        QCOMPARE(headers->rootObject()->window(), nullptr);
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

void ApplicationGuiTests::trackHeaderLaneMenuTogglesBothLanes() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    editor.resize(1100, 500);
    editor.show();
    auto *header = editor.findChild<TrackListHeaderView *>();
    QVERIFY(header && header->rootObject());
    auto *menuButton = header->rootObject()->findChild<QQuickItem *>(QStringLiteral("btnLaneOptions"));
    QVERIFY(menuButton);
    QVERIFY(QTest::qWaitForWindowExposed(&editor));
    const auto choose = [&](const QString &name, bool wasChecked,
                            Qt::Key navigation = Qt::Key_unknown) {
        TestSupport::trackMouseClick(menuButton, Qt::LeftButton, Qt::NoModifier,
                                     menuButton->boundingRect().center());
        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = TestSupport::popupControl(name)));
        QCOMPARE(entry->property("marked").toBool(), wasChecked);
        const QPointer<QQuickWindow> popup(entry->window());
        if (navigation != Qt::Key_unknown) {
            QTest::keyClick(popup, navigation);
            QTRY_VERIFY(entry->hasActiveFocus());
            QTest::keyClick(popup, Qt::Key_Space);
        } else {
            TestSupport::clickPopupControl(entry);
        }
        QTRY_VERIFY(!popup || !popup->isVisible());
    };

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

    choose(QStringLiteral("menu_actionTempoLane"), true);
    QVERIFY(!tempoLane->isVisible() && !tempoHeader->isVisible());
    QVERIFY(meterLane->isVisible() && meterHeader->isVisible());
    choose(QStringLiteral("menu_actionTimeSignatureLane"), true);
    QVERIFY(!meterLane->isVisible() && !meterHeader->isVisible());

    // The track editor's menu owns only its own window: toggling it here must
    // not touch the piano roll's appearance option.
    const auto pianoRollTimeLane = appOptions->appearance()->showTimeLane;
    choose(QStringLiteral("menu_actionTimeLane"), false);
    QVERIFY(timeLane->isVisible() && timeHeader->isVisible());
    QCOMPARE(appOptions->appearance()->showTimeLane, pianoRollTimeLane);
    choose(QStringLiteral("menu_actionTimeLane"), true, Qt::Key_Down);
    QVERIFY(!timeLane->isVisible() && !timeHeader->isVisible());
    QCOMPARE(appOptions->appearance()->showTimeLane, pianoRollTimeLane);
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
    auto *header = editor.findChild<TrackListHeaderView *>();
    auto *timeline = editor.findChild<TimelineItem *>(QStringLiteral("tracksTimelineView"));
    QVERIFY(header && header->rootObject() && timeline);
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
    QCOMPARE(header->rootObject()->width(), sidebar->width());
    QCOMPARE(timeline->width(), canvas->width());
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

void ApplicationGuiTests::trackColorMenuPreviewsAndCommits() {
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
    const auto swatchName = QStringLiteral("trackColor%1").arg(chosenColor);
    for (const bool commit : {false, true}) {
        TestSupport::trackMouseClick(controls->rootObject(), Qt::RightButton, Qt::NoModifier,
                                     menuPoint);
        QQuickItem *colorAction = nullptr;
        QTRY_VERIFY((colorAction = TestSupport::popupControl({}, TrackControlView::tr("Track color"))));
        TestSupport::clickPopupControl(colorAction);
        QQuickItem *swatch = nullptr;
        QTRY_VERIFY((swatch = TestSupport::popupControl(swatchName)));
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
            QCOMPARE(track->colorIndex(), originalColor);
            QCOMPARE(runtime.documentVersion(), before);
        }
    }
    QCOMPARE(track->colorIndex(), chosenColor);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    historyManager->undo();
    QCOMPARE(track->colorIndex(), originalColor);
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QCOMPARE(track->colorIndex(), chosenColor);
}

void ApplicationGuiTests::trackAppendSlotRemainsTheLastRow() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    editor.resize(1100, 500);
    editor.show();
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Lead");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));

    auto *list = editor.findChild<TrackListView *>();
    QVERIFY(list);
    QTRY_VERIFY(list->rootObject() && !list->rootObject()->size().isEmpty());
    const auto assertAppendRowLast = [list] {
        const auto slot = list->rowRect(list->trackCount());
        QVERIFY(slot.isValid());
        QVERIFY(!list->trackAt(list->trackCount()));
        QCOMPARE(list->rowAt(slot.center()), list->trackCount());
        TestSupport::trackMouseClick(list->rootObject(), Qt::LeftButton, Qt::NoModifier, slot.center().toPoint());
        QVERIFY(list->currentRow() < list->trackCount());
    };
    QCOMPARE(list->trackCount(), 1);
    assertAppendRowLast();

    // Inserting above the end keeps the placeholder in place.
    draft.name = QStringLiteral("Harmony");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    QCOMPARE(list->trackCount(), 2);
    assertAppendRowLast();

    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(list->trackCount(), 1);
    assertAppendRowLast();
}
