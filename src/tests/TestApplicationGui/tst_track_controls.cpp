#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Controls/LevelMeterManager.h"
#include "UI/Controls/TrackColorSwatchWidget.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListHeaderView.h"
#include <QQuickWindow>
#include "UI/Views/TrackEditor/TrackListView.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Views/TrackEditor/InfoLane/TempoLaneView.h"
#include "UI/Views/TrackEditor/InfoLane/TimeAxisLaneView.h"
#include "UI/Views/TrackEditor/InfoLane/TimeSignatureLaneView.h"
#include "UI/Views/MixConsole/MixConsoleView.h"
#include "UI/Views/MixConsole/ChannelView.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/InlineEditLabel.h>
#include <lite/GUI/Controls/LevelMeter.h>
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include <lite/GUI/Controls/OverlaySplitter.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QInputMethodEvent>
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
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTimer>
#include <QWindow>
#include <QWheelEvent>
#include <QScrollBar>
#include <QtTest/QTest>

void ApplicationGuiTests::mixerChannelInputsAndLevelsStayScoped_data() {
    QTest::addColumn<bool>("master");
    QTest::newRow("track") << false;
    QTest::newRow("master") << true;
}

void ApplicationGuiTests::mixerChannelInputsAndLevelsStayScoped() {
    QFETCH(bool, master);
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Mixer channel");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    MixConsoleView console;
    ThemeManager::instance()->addStyleRoot(&console);
    const auto restoreStyle =
        qScopeGuard([&] { ThemeManager::instance()->removeStyleRoot(&console); });
    console.resize(720, 520);
    console.show();
    console.activateWindow();
    QTRY_VERIFY(console.isActiveWindow());
    ChannelView *channel = nullptr;
    ChannelView *otherChannel = nullptr;
    for (auto *candidate : console.findChildren<ChannelView *>()) {
        if (candidate->isMasterChannel() == master)
            channel = candidate;
        else
            otherChannel = candidate;
    }
    QVERIFY(channel && otherChannel);
    if (!master) {
        auto *list = console.findChild<QListWidget *>();
        QVERIFY(list);
        Automation::TrackDraftDto neighbor;
        neighbor.name = QStringLiteral("Neighbor channel");
        QVERIFY(runtime.project().insertTrack(commandContext(), 1, neighbor));
        QCOMPARE(list->count(), 2);
        auto *neighborChannel = qobject_cast<ChannelView *>(list->itemWidget(list->item(1)));
        QVERIFY(neighborChannel && neighborChannel != channel);
        auto *index = channel->findChild<QLabel *>("lbIndex");
        auto *neighborIndex = neighborChannel->findChild<QLabel *>("lbIndex");
        QVERIFY(index && neighborIndex);
        const auto moved =
            runtime.project().moveTrack(commandContext(), Automation::TrackId(track->id()), 2);
        QVERIFY(moved && moved.get().changed);
        QCOMPARE(context->m_appModel->tracks().last(), track);
        auto *meters = AppContext::instance<LevelMeterManager>();
        QVERIFY(meters);
        QCOMPARE(list->itemWidget(list->item(1)), channel);
        QCOMPARE(list->itemWidget(list->item(0)), neighborChannel);
        QCOMPARE(channel->levelMeter()->viewModel(), meters->viewModelAt(1));
        QCOMPARE(neighborChannel->levelMeter()->viewModel(), meters->viewModelAt(0));
        QCOMPARE(index->text(), QLocale().toString(2));
        QCOMPARE(neighborIndex->text(), QLocale().toString(1));
        QVERIFY(runtime.history().undo(commandContext()));
        QCOMPARE(list->itemWidget(list->item(0)), channel);
        QCOMPARE(channel->levelMeter()->viewModel(), meters->viewModelAt(0));
        QCOMPARE(index->text(), QLocale().toString(1));
        QCOMPARE(neighborIndex->text(), QLocale().toString(2));
        QVERIFY(runtime.history().redo(commandContext()));
        QCOMPARE(list->itemWidget(list->item(1)), channel);
        QCOMPARE(&channel->context(), track);
    }
    auto *gain = channel->findChild<InlineEditLabel *>("elGain");
    auto *pan = channel->findChild<InlineEditLabel *>("elPan");
    QVERIFY(gain && pan);
    QTRY_VERIFY(gain->isVisible() && pan->isVisible());
    const auto control = [&] {
        return master ? context->m_appModel->masterControl() : track->control();
    };
    const auto initial = control();
    const auto other = master ? track->control() : context->m_appModel->masterControl();
    const auto enter = [&](InlineEditLabel *label, const QString &value,
                           Qt::Key finish = Qt::Key_Return) {
        QTest::mouseDClick(label, Qt::LeftButton);
        QTRY_VERIFY(qobject_cast<QLineEdit *>(QApplication::focusWidget()));
        auto *input = qobject_cast<QLineEdit *>(QApplication::focusWidget());
        QTest::keySequence(input, QKeySequence::SelectAll);
        QInputMethodEvent textInput;
        textInput.setCommitString(value);
        QApplication::sendEvent(input, &textInput);
        QTest::keyClick(input, finish);
    };
    historyManager->reset();
    const auto before = runtime.documentVersion();
    enter(gain, QLocale().toString(-6.0, 'f', 1));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(control().gain(), -6.0);
    QCOMPARE(gain->text(), QLocale().toString(-6.0, 'f', 1));
    const auto *gainEdit = historyManager->nextUndoEntry();
    enter(gain, QStringLiteral("invalid"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(control().gain(), -6.0);
    QCOMPARE(gain->text(), QLocale().toString(-6.0, 'f', 1));
    QCOMPARE(historyManager->nextUndoEntry(), gainEdit);
    enter(gain, QLocale().toString(-12.0, 'f', 1), Qt::Key_Escape);
    QCOMPARE(control().gain(), -6.0);
    QCOMPARE(historyManager->nextUndoEntry(), gainEdit);
    enter(gain, QStringLiteral("-∞"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(control().gain(), -54.0);
    QCOMPARE(gain->text(), QStringLiteral("-∞"));
    enter(gain, QLocale().toString(-6.0, 'f', 1));
    QCOMPARE(control().gain(), -6.0);
    enter(pan, QLocale().toString(-100));
    QCOMPARE(control().pan(), -1.0);
    QCOMPARE(pan->text(), QStringLiteral("L100"));
    enter(pan, QLocale().toString(100));
    QCOMPARE(control().pan(), 1.0);
    QCOMPARE(pan->text(), QStringLiteral("R100"));
    enter(pan, QStringLiteral("L25"));
    QCOMPARE(control().pan(), -0.25);
    QCOMPARE(pan->text(), QStringLiteral("L25"));
    enter(pan, QStringLiteral("R40"));
    QCOMPARE(control().pan(), 0.4);
    QCOMPARE(pan->text(), QStringLiteral("R40"));
    enter(pan, QStringLiteral("C"));
    QCOMPARE(control().pan(), 0.0);
    enter(pan, QLocale().toString(-10));
    QCOMPARE(control().pan(), -0.1);
    QCOMPARE(pan->text(), QStringLiteral("L10"));
    const auto applied = runtime.documentVersion();
    QCOMPARE(applied.revision, before.revision + 9);
    const auto *panEdit = historyManager->nextUndoEntry();
    enter(pan, QStringLiteral("invalid"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), applied);
    QCOMPARE(historyManager->nextUndoEntry(), panEdit);
    QCOMPARE(control().pan(), -0.1);
    QCOMPARE(pan->text(), QStringLiteral("L10"));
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
    auto *meter = channel->levelMeter();
    auto *levels = meter->viewModel();
    auto *otherLevels = otherChannel->levelMeter()->viewModel();
    auto *peakLabel = channel->findChild<QLabel *>("lbPeakLevel");
    QVERIFY(levels && otherLevels && peakLabel);
    levels->setLevels(3, 6);
    otherLevels->setLevels(3, 3);
    QVERIFY(levels->clippedL() && levels->clippedR());
    QVERIFY(otherLevels->clippedL() && otherLevels->clippedR());
    QCOMPARE(peakLabel->text(), QStringLiteral("+") + QLocale().toString(6.0, 'f', 1));
    QTRY_VERIFY(levels->displayedPeakL() > 0.01 && levels->displayedPeakR() > 0.01);
    QVERIFY(meter->property("showValueWhenHover").toBool());
    const auto hover = [&](QPoint position) {
        const auto type = meter->rect().contains(position) ? QEvent::HoverMove : QEvent::HoverLeave;
        QHoverEvent moved(type, position, meter->mapToGlobal(position), QPointF{});
        QApplication::sendEvent(meter, &moved);
    };
    hover({-1, -1});
    // The readout reaches the left margin, outside the independently animated peak holds.
    const auto readoutMargin = [&] {
        const auto frame = meter->grabFramebuffer();
        const int margin = qRound(meter->property("padding").toDouble() * frame.devicePixelRatio());
        return frame.copy(1, 0, qMax(1, margin - 3), frame.height());
    };
    const auto withoutReadout = readoutMargin();
    QVERIFY(!withoutReadout.isNull());
    const QPoint upper(meter->width() / 2, meter->height() / 3);
    const QPoint lower(meter->width() / 2, meter->height() * 2 / 3);
    hover(upper);
    QTRY_VERIFY(readoutMargin() != withoutReadout);
    const auto upperReadout = readoutMargin();
    hover(lower);
    QTRY_VERIFY(readoutMargin() != upperReadout);
    const auto indicatorY = meter->property("padding").toDouble() +
                            meter->property("clipIndicatorLength").toDouble() / 2;
    hover({meter->width() / 2, qRound(indicatorY)});
    QTRY_COMPARE(readoutMargin(), withoutReadout);
    hover(upper);
    QTRY_VERIFY(readoutMargin() != withoutReadout);
    hover({-1, -1});
    QTRY_COMPARE(readoutMargin(), withoutReadout);
    QVERIFY(levels->clippedL() && levels->clippedR());
    QTest::mouseClick(meter, Qt::LeftButton, Qt::NoModifier, QPoint(meter->width() / 2, 10));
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
    const auto clearDialogParent = qScopeGuard([] { trackController->setParentWidget(nullptr); });
    TrackEditorView editor;
    for (int index = 0; index < 12; ++index) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Track %1").arg(index + 1);
        QVERIFY(runtime.project().insertTrack(commandContext(), index, draft));
    }
    auto *canvas = editor.findChild<TracksRhiWidget *>();
    auto *headers = editor.findChild<TrackListView *>();
    QVERIFY(canvas && headers);

    editor.resize(1100, 500);
    editor.show();
    editor.activateWindow();
    QTRY_VERIFY(editor.isActiveWindow());
    QVERIFY(editor.setViewScale(1.0, 1.0));
    QVERIFY(editor.centerAt(9600, 5));
    const auto headerInput = origin != QStringLiteral("tempo") && origin != QStringLiteral("meter");
    QWidget *target = headers;
    if (origin == QStringLiteral("tempo"))
        target = editor.findChild<TempoLaneView *>();
    else if (origin == QStringLiteral("meter"))
        target = editor.findChild<TimeSignatureLaneView *>();
    QVERIFY(target && target->isVisible());
    historyManager->reset();
    const auto document = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
        auto position = target->rect().center();
        if (origin == QStringLiteral("index"))
            position.setX(12);
        if (origin == QStringLiteral("level"))
            position.setX(target->width() - 6);
        QWheelEvent event(QPointF(position), QPointF(target->mapToGlobal(position)), {}, {0, delta},
                          Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(target, &event);
    };
    const auto beforeScroll = editor.viewState();
    wheel(-120, Qt::NoModifier);
    QTRY_VERIFY(editor.viewState().centerTrackIndex > beforeScroll.centerTrackIndex);
    QTRY_COMPARE(qRound(headers->scrollOffset()),
                 qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
    QCOMPARE(editor.viewState().verticalScale, beforeScroll.verticalScale);
    const auto beforeScale = editor.viewState();
    const auto rowHeight = headers->rowRect(0).height();
    wheel(120, Qt::AltModifier);
    QTRY_VERIFY(editor.viewState().verticalScale > beforeScale.verticalScale);
    QTRY_VERIFY(headers->rowRect(0).height() > rowHeight);
    QTRY_COMPARE(qRound(headers->scrollOffset()),
                 qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
    if (origin == QStringLiteral("header")) {
        const auto visibleSinger = [&] {
            const int row = headers->rowAt(headers->rect().center());
            auto *singer = TestSupport::sidebarControl(headers, row, QStringLiteral("cbSinger"));
            return singer && singer->isVisible();
        };
        QVERIFY(visibleSinger());
        wheel(-240, Qt::AltModifier);
        QTRY_VERIFY(editor.viewState().verticalScale < beforeScale.verticalScale);
        QTRY_VERIFY(!visibleSinger());
        QTRY_COMPARE(qRound(headers->scrollOffset()),
                     qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
        wheel(240, Qt::AltModifier);
        QTRY_VERIFY(visibleSinger());
        QTRY_COMPARE(qRound(headers->scrollOffset()),
                     qRound(TestSupport::trackItem(canvas)->scrollOffset().y()));
    }
    if (!headerInput) {
        const auto beforeHorizontalScale = editor.viewState();
        wheel(120, Qt::ControlModifier);
        QTRY_VERIFY(editor.viewState().horizontalScale > beforeHorizontalScale.horizontalScale);
        const auto beforeHorizontalScroll = editor.viewState();
        wheel(-120, Qt::ShiftModifier);
        QTRY_VERIFY(editor.viewState().centerTick > beforeHorizontalScroll.centerTick);
        QCOMPARE(editor.viewState().horizontalScale, beforeHorizontalScroll.horizontalScale);
    }
    QCOMPARE(runtime.documentVersion(), document);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackHeaderLaneMenuTogglesBothLanes() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setParentWidget(nullptr); });
    TrackEditorView editor;
    editor.resize(1100, 500);
    editor.show();
    QTRY_VERIFY(editor.isVisible());

    auto *header = editor.findChild<TrackListHeaderView *>();
    QVERIFY(header);
    QVERIFY(header->rootObject());
    auto *menuButton = header->rootObject()->findChild<QQuickItem *>(QStringLiteral("btnLaneOptions"));
    auto *menu = header->rootObject()->findChild<QObject *>(QStringLiteral("laneVisibilityMenu"));
    QVERIFY(menuButton && menu);
    const auto buttonPoint = menuButton->mapToScene(menuButton->boundingRect().center()).toPoint();
    QTest::mouseClick(header, Qt::LeftButton, Qt::NoModifier, buttonPoint);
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

    auto *tempoLane = editor.findChild<TempoLaneView *>();
    auto *tempoHeader = editor.findChild<QWidget *>(QStringLiteral("tempoLaneHeaderView"));
    auto *meterLane = editor.findChild<TimeSignatureLaneView *>();
    auto *meterHeader = editor.findChild<QWidget *>(QStringLiteral("timeSignatureLaneHeaderView"));
    auto *timeLane = editor.findChild<TimeAxisLaneView *>();
    auto *timeHeader = editor.findChild<QWidget *>(QStringLiteral("timeLaneHeaderView"));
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
    const auto clearDialogParent = qScopeGuard([] { trackController->setParentWidget(nullptr); });
    TrackEditorView editor;
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Original lead");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    auto *headers = editor.findChild<TrackListView *>();
    QVERIFY(headers);
    editor.resize(1100, 500);
    editor.show();
    editor.activateWindow();
    QTRY_VERIFY(editor.isActiveWindow() && TestSupport::sidebarRow(headers, 0));
    auto *mute = TestSupport::sidebarControl(headers, 0, QStringLiteral("btnMute"));
    auto *solo = TestSupport::sidebarControl(headers, 0, QStringLiteral("btnSolo"));
    auto *name = TestSupport::sidebarControl(headers, 0, QStringLiteral("leTrackName"));
    QVERIFY(mute && solo && name && name->isVisible());
    historyManager->reset();
    const auto before = runtime.documentVersion();

    const auto originalModel = TestSupport::projectSnapshot(*context->m_appModel);
    auto *splitter = editor.findChild<OverlaySplitter *>("trackSplitter");
    auto *grip = editor.findChild<SplitterOverlayGrip *>();
    QVERIFY(splitter && grip && grip->isVisible());
    const auto originalSizes = splitter->sizes();
    const auto dragBy = [&](int distance) {
        const auto local = grip->rect().center();
        const auto global = grip->mapToGlobal(local);
        QTest::mousePress(grip, Qt::LeftButton, Qt::NoModifier, local);
        const QPoint delta(distance, 0);
        QMouseEvent move(QEvent::MouseMove, QPointF(local + delta), QPointF(global + delta),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(grip, &move);
        QTest::mouseRelease(grip, Qt::LeftButton);
    };
    auto *panel = splitter->widget(0);
    dragBy(-splitter->width());
    QTRY_COMPARE(panel->width(), panel->minimumWidth());
    QVERIFY(name->isVisible() && splitter->widget(1)->isVisible());
    dragBy(splitter->width());
    QTRY_COMPARE(panel->width(), panel->maximumWidth());
    dragBy(originalSizes.first() - splitter->sizes().first());
    QTRY_COMPARE(splitter->sizes(), originalSizes);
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
    QTRY_VERIFY(headers->quickWindow()->activeFocusItem() &&
                headers->quickWindow()->activeFocusItem()->objectName() ==
                    QStringLiteral("inlineEditTextField"));
    QTest::keySequence(headers, QKeySequence::SelectAll);
    QTest::keyClicks(headers, "Discarded name");
    QTest::keyClick(headers, Qt::Key_Escape);
    QCOMPARE(track->name(), draft.name);
    QCOMPARE(name->property("text").toString(), draft.name);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);

    TestSupport::clickSidebarItem(headers, name, true);
    QTRY_VERIFY(headers->quickWindow()->activeFocusItem() &&
                headers->quickWindow()->activeFocusItem()->objectName() ==
                    QStringLiteral("inlineEditTextField"));
    QTest::keySequence(headers, QKeySequence::SelectAll);
    QTest::keyClicks(headers, "Edited lead");
    QTest::keyClick(headers, Qt::Key_Return);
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
    QTest::mouseClick(header, Qt::LeftButton, Qt::NoModifier,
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
    const auto clearDialogParent = qScopeGuard([] { trackController->setParentWidget(nullptr); });
    TrackEditorView editor;
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Color preview");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    auto *controls = editor.findChild<TrackListView *>();
    QVERIFY(controls);
    editor.resize(1100, 500);
    editor.show();
    editor.activateWindow();
    QTRY_VERIFY(editor.isActiveWindow() && controls->isVisible());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto originalColor = track->colorIndex();
    const int chosenColor = originalColor == 1 ? 2 : 1;
    const QPoint menuPoint(48, 16);
    QTest::mouseClick(controls, Qt::RightButton, Qt::NoModifier, menuPoint);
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
    const auto clearDialogParent = qScopeGuard([] { trackController->setParentWidget(nullptr); });
    TrackEditorView editor;
    editor.resize(1100, 500);
    editor.show();
    QTRY_VERIFY(editor.isVisible());
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Lead");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));

    auto *list = editor.findChild<TrackListView *>();
    QVERIFY(list);
    const auto assertAppendRowLast = [list] {
        const auto slot = list->rowRect(list->trackCount());
        QVERIFY(slot.isValid());
        QVERIFY(!list->trackAt(list->trackCount()));
        QTRY_COMPARE(list->rowAt(slot.center()), list->trackCount());
        QTest::mouseClick(list, Qt::LeftButton, Qt::NoModifier, slot.center().toPoint());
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
