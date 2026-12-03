#include "tst_application_gui.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/QuickItems.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/Audio/AudioContext.h"
#include "UI/Views/MixConsole/MixConsoleModel.h"
#include "UI/Views/MixConsole/MixConsoleView.h"
#include "UI/Window/EditorWorkspaceHost.h"

#include <lite/GUI/Controls/MixerSliderItem.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <TalcsDspx/DspxTrackContext.h>
#include <QQuickWidget>
#include <QAccessible>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QTouchEvent>
#include <QWheelEvent>
#include <QtTest/QTest>

void ApplicationGuiTests::mixingFromTheWorkspacePreviewsCommitsAndCancels_data() {
    QTest::addColumn<bool>("touch");
    QTest::addColumn<bool>("master");
    QTest::addColumn<bool>("nativeTrackpad");
    QTest::newRow("track-mouse") << false << false << false;
    QTest::newRow("master-touch") << true << true << false;
    QTest::newRow("direct-screen-with-native-trackpad") << true << true << true;
}

void ApplicationGuiTests::mixingFromTheWorkspacePreviewsCommitsAndCancels() {
    QFETCH(bool, master);
    QFETCH(bool, touch);
    QFETCH(bool, nativeTrackpad);
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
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
    auto *scene = host.window->findChild<EditorWorkspaceHost *>();
    QVERIFY(scene && mix->quickContent());
    if (nativeTrackpad)
        scene->setAttribute(Qt::WA_AcceptTouchEvents, false);
    auto *model = mix->mixModel();
    auto *channel = master ? model->master() : model->channelAt(0);
    auto *track = context->m_appModel->tracks().first();
    auto *audio = audioContext;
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
    auto *window = host.window->windowHandle();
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
    auto *device = QTest::createTouchDevice();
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
    if (nativeTrackpad)
        QVERIFY(!scene->testAttribute(Qt::WA_AcceptTouchEvents));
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
