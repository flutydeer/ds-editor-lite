#include "tst_native_desktop.h"
#include "PianoEditorFixture.h"
#include "../TestSupport/RenderedColors.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/PointerEvents.h"
#include "../TestSupport/PointerInput.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollUtils.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorCanvasItem.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/ActionSequence.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QCursor>
#include <QEventLoop>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTouchEvent>
#include <QPointingDevice>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>

using NativePiano::ExistingNoteFixture;
using NativePiano::resizeCanvasWindow;
using NativePiano::sendStationaryHover;

void NativeDesktopTests::noteEraseStrokeCancelsAndCommitsAtomically_data() {
    QTest::addColumn<bool>("penEraser");
    QTest::addColumn<bool>("edgeScroll");
    QTest::newRow("mouse") << false << false;
    QTest::newRow("pen-eraser-under-draw-tool") << true << false;
    QTest::newRow("mouse-edge-scroll") << false << true;
}

void NativeDesktopTests::noteEraseStrokeCancelsAndCommitsAtomically() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    QFETCH(bool, penEraser);
    QFETCH(bool, edgeScroll);
    ExistingNoteFixture fixture;
    fixture.initialize(edgeScroll ? 38400 : 3840);
    if (QTest::currentTestFailed())
        return;
    fixture.addSecondNote();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    const auto secondCenterTick =
        edgeScroll ? static_cast<int>(std::ceil(canvas.endTick())) + 360 : 1440;
    if (edgeScroll) {
        QVERIFY(fixture.runtime().notes().moveNotes(
            fixture.command(), Automation::ClipId(fixture.clip->id()),
            {Automation::NoteId(fixture.secondNoteId)}, secondCenterTick - 1440, 0));
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!canvas.boundingRect().toRect().contains(fixture.pointFor(secondCenterTick, 62)));
        historyManager->reset();
    }
    canvas.setEditMode(penEraser ? ClipEditorGlobal::DrawNote : ClipEditorGlobal::EraseNote);
    const auto first = fixture.pointFor(720, 60);
    auto second = fixture.pointFor(1440, 62);
    if (edgeScroll)
        second.setX(canvas.width() - 2);
    QVERIFY(canvas.boundingRect().toRect().contains(first) && canvas.boundingRect().toRect().contains(second));
    const QList<int> erased{fixture.noteId, fixture.secondNoteId};
    const auto before = fixture.runtime().documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const QPointingDevice pen(
        QStringLiteral("Fixture note eraser"), 1004, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Eraser,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const auto cancelPointer = qScopeGuard([&] {
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(canvas.window(), &deactivate);
        if (edgeScroll)
            QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, second);
    });
    const auto press = [&] {
        if (edgeScroll) {
            QVERIFY(canvas.centerAt(1920, 60));
            fixture.waitForFrame();
            if (QTest::currentTestFailed())
                return;
            QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, first);
            QVERIFY(QGuiApplication::mouseButtons().testFlag(Qt::LeftButton));
            return;
        }
        if (penEraser)
            QVERIFY(TestSupport::sendTabletEvent(*canvas.window(), pen, QEvent::TabletPress, first, 0.7,
                                                 Qt::LeftButton, Qt::LeftButton));
        else
            QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, first);
    };
    const auto move = [&] {
        if (edgeScroll) {
            const auto startTick = canvas.startTick();
            QCursor::setPos(canvas.mapToGlobal(second).toPoint());
            QTest::mouseMove(canvas.window(), second);
            QTRY_VERIFY(canvas.startTick() > startTick);
            QTRY_VERIFY(appStatus->pianoRollNoteErasePreview.get().contains(fixture.secondNoteId));
            return;
        }
        if (penEraser)
            QVERIFY(TestSupport::sendTabletEvent(*canvas.window(), pen, QEvent::TabletMove, second, 0.7,
                                                 Qt::NoButton, Qt::LeftButton));
        else
            QTest::mouseMove(canvas.window(), second);
    };
    const auto release = [&] {
        if (edgeScroll) {
            QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, second);
            const auto stoppedTick = canvas.startTick();
            QTest::qWait(80);
            QCOMPARE(canvas.startTick(), stoppedTick);
            return;
        }
        if (penEraser)
            QVERIFY(TestSupport::sendTabletEvent(*canvas.window(), pen, QEvent::TabletRelease, second, 0,
                                                 Qt::LeftButton, Qt::NoButton));
        else
            QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, second);
    };
    press();
    move();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(appStatus->pianoRollNoteErasePreview.get(), erased);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.clip->notes().count(), 2);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QTest::keyClick(canvas.window(), Qt::Key_Escape);
    release();
    QVERIFY(appStatus->pianoRollNoteErasePreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.clip->notes().count(), 2);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());

    press();
    move();
    release();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(fixture.clip->notes().count(), 0);
    QVERIFY(appStatus->pianoRollNoteErasePreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    historyManager->undo();
    QCOMPARE(fixture.clip->notes().count(), 2);
    QVERIFY(fixture.clip->findNoteById(fixture.noteId));
    QVERIFY(fixture.clip->findNoteById(fixture.secondNoteId));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    canvas.setEditMode(ClipEditorGlobal::Select);
    if (edgeScroll) {
        QVERIFY(canvas.centerAt(1920, 60));
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
    }
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, first);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
    if (edgeScroll) {
        QVERIFY(canvas.centerAt(secondCenterTick, 62));
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        second = fixture.pointFor(secondCenterTick, 62);
    }
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, second);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.secondNoteId});
}

void NativeDesktopTests::noteSplittingSnapsAndUndoRestoresThePhrase_data() {
    QTest::addColumn<bool>("refusedPen");
    QTest::newRow("mouse") << false;
    QTest::newRow("refused-eraser-then-mouse") << true;
}

void NativeDesktopTests::noteSplittingSnapsAndUndoRestoresThePhrase() {
    QFETCH(bool, refusedPen);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    if (refusedPen && QGuiApplication::platformName() == QStringLiteral("windows"))
        QSKIP("Windows native pen hover requires pointer messages from a physical device");
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    canvas.setEditMode(ClipEditorGlobal::SplitNote);
    const auto before = fixture.runtime().documentVersion();
    const auto splitColor = ThemeManager::instance()->semanticColor(ThemeToken::EditorSplitLine);
    const auto linePosition = fixture.pointFor(720, 60);
    const auto splitLineVisible = [&] {
        const auto frame = canvas.window()->grabWindow();
        const auto physical = linePosition * frame.devicePixelRatio();
        const QRect region(physical - QPoint(2, 2), QSize(5, 5));
        return TestSupport::countColor(frame.copy(region), splitColor, 8) > 0;
    };
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, fixture.pointFor(480, 60));
    QCOMPARE(fixture.clip->notes().count(), 1);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    const auto position = fixture.pointFor(730, 60);
    QTest::mouseMove(canvas.window(), position);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(splitLineVisible());
    QTest::mouseMove(canvas.window(), fixture.pointFor(1440, 64));
    QTRY_VERIFY(!splitLineVisible());
    QTest::mouseMove(canvas.window(), position);
    QTRY_VERIFY(splitLineVisible());
    QCOMPARE(fixture.clip->notes().count(), 1);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    if (refusedPen) {
        const auto content = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
        const auto *undo = historyManager->nextUndoEntry();
        const QPointingDevice eraser(
            QStringLiteral("Fixture split-tool eraser"), 1012, QInputDevice::DeviceType::Stylus,
            QPointingDevice::PointerType::Eraser,
            QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
        const auto leaveRange = [&] {
            QTabletEvent leave(QEvent::TabletLeaveProximity, &eraser, position,
                               canvas.mapToGlobal(position), 0.0, 0, 0, 0, 0, 0, Qt::NoModifier,
                               Qt::NoButton, Qt::NoButton);
            QApplication::sendEvent(qApp, &leave);
        };
        const auto restorePointer = qScopeGuard(leaveRange);
        TestSupport::sendTabletEvent(*canvas.window(), eraser, QEvent::TabletMove, position, 0.0,
                                     Qt::NoButton, Qt::NoButton);
        QMouseEvent hover(QEvent::MouseMove, position, canvas.mapToGlobal(position), Qt::NoButton,
                          Qt::NoButton, Qt::NoModifier, &eraser);
        QApplication::sendEvent(canvas.window(), &hover);
        QTRY_COMPARE(canvas.cursor().shape(), Qt::ForbiddenCursor);
        TestSupport::sendTabletEvent(*canvas.window(), eraser, QEvent::TabletPress, position, 0.8,
                                     Qt::LeftButton, Qt::LeftButton);
        TestSupport::sendTabletEvent(*canvas.window(), eraser, QEvent::TabletRelease, position, 0.0,
                                     Qt::LeftButton, Qt::NoButton);
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), content);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        leaveRange();
        // Qt filters QPA mouse moves that leave the global position unchanged.
        QTest::mouseMove(canvas.window(), position + QPoint(1, 0));
        QTRY_VERIFY(canvas.cursor().shape() != Qt::ForbiddenCursor);
        QTest::mouseMove(canvas.window(), position);
    }
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, position);
    QCOMPARE(fixture.clip->notes().count(), 2);
    const auto *first = fixture.clip->findNoteById(fixture.noteId);
    QVERIFY(first);
    QCOMPARE(first->localStart(), 480);
    QCOMPARE(first->length(), 240);
    const Note *continuation = nullptr;
    for (const auto *note : fixture.clip->notes()) {
        if (note->id() != fixture.noteId)
            continuation = note;
    }
    QVERIFY(continuation);
    QCOMPARE(continuation->localStart(), 720);
    QCOMPARE(continuation->length(), 240);
    QCOMPARE(continuation->keyIndex(), first->keyIndex());
    QCOMPARE(continuation->lyric(), QStringLiteral("-"));
    QCOMPARE(continuation->language(), first->language());
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    QTRY_VERIFY(!splitLineVisible());
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    historyManager->undo();
    QCOMPARE(fixture.clip->notes().count(), 1);
    const auto *restored = fixture.clip->findNoteById(fixture.noteId);
    QVERIFY(restored);
    QCOMPARE(restored->localStart(), 480);
    QCOMPARE(restored->length(), 480);
    QCOMPARE(restored->lyric(), QStringLiteral("la"));
    QVERIFY(!historyManager->canUndo());
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    canvas.setEditMode(ClipEditorGlobal::Select);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, fixture.pointFor(840, 60));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
}

void NativeDesktopTests::movingSelectedNotesCommitsAtomically() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize(38400);
    if (QTest::currentTestFailed())
        return;
    fixture.addSecondNote();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    auto *first = fixture.clip->findNoteById(fixture.noteId);
    auto *second = fixture.clip->findNoteById(fixture.secondNoteId);
    QVERIFY(first && second);
    const auto before = fixture.runtime().documentVersion();
    const auto selectRange = [&](double upperKey, double lowerKey) {
        const auto start = fixture.pointFor(240, upperKey);
        const auto end = fixture.pointFor(1800, lowerKey);
        QVERIFY(canvas.boundingRect().toRect().contains(start) && canvas.boundingRect().toRect().contains(end));
        // QTest holds simulated buttons only; defer unrelated native input until release.
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas.window(), end);
        const auto preview = appStatus->selectedNotes.get();
        if (preview.size() != 2) {
            qWarning() << "Unexpected marquee preview:" << preview << "press/release:" << start
                       << end << "native cursor:" << canvas.mapFromGlobal(QCursor::pos());
            qWarning().noquote() << recentInput.join('\n');
        }
        QCOMPARE(preview.size(), 2);
        sendStationaryHover(canvas, start);
        QCOMPARE(appStatus->selectedNotes.get(), preview);
        fixture.waitForFrame(QEventLoop::ExcludeUserInputEvents);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, end);
        QCoreApplication::processEvents();
        const auto selected = appStatus->selectedNotes.get();
        if (selected != preview) {
            qWarning() << "Selection changed while presenting the drag preview:" << preview
                       << selected << "press/release:" << start << end
                       << "native cursor:" << canvas.mapFromGlobal(QCursor::pos());
            qWarning().noquote() << recentInput.join('\n');
        }
        QCOMPARE(selected, preview);
        QVERIFY(selected.contains(first->id()) && selected.contains(second->id()));
    };
    selectRange(64, 58);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::ControlModifier, fixture.pointFor(1440, 62));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{first->id()});
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::ControlModifier, fixture.pointFor(1440, 62));
    QCOMPARE(appStatus->selectedNotes.get().size(), 2);
    const auto start = fixture.pointFor(720, 60);
    const auto end = fixture.pointFor(1200, 61);
    for (bool commit : {false, true}) {
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas.window(), end);
        QVERIFY(editSessionManager->hasActiveTransaction());
        QCOMPARE(first->localStart(), 480);
        QCOMPARE(second->localStart(), 1200);
        QCOMPARE(fixture.runtime().documentVersion(), before);
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        if (!commit)
            QTest::keyClick(canvas.window(), Qt::Key_Escape);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, end);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(first->localStart(), commit ? 960 : 480);
        QCOMPARE(second->localStart(), commit ? 1680 : 1200);
        QCOMPARE(first->keyIndex(), commit ? 61 : 60);
        QCOMPARE(second->keyIndex(), commit ? 63 : 62);
        QCOMPARE(historyManager->canUndo(), commit);
    }
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    const auto *entry = historyManager->nextUndoEntry();
    QVERIFY(entry && entry->focusTransition());
    const auto focus = entry->focusTransition()->after;
    const auto editedVersion = fixture.runtime().documentVersion();
    const auto editedModel = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto originalSize = canvas.size();
    const auto originalView = canvas.viewState();
    resizeCanvasWindow(canvas, {qRound(originalSize.width()), 200});
    QVERIFY(canvas.setViewScale(5.0, 8.0));
    QVERIFY(canvas.centerAt(1200, 61));
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    const auto zoomed = canvas.viewState();
    QVERIFY(canvas.revealFocus(focus, false));
    QCOMPARE(canvas.viewState(), zoomed);
    auto fit = focus;
    fit.revealMode = FocusRevealMode::FitAll;
    QCOMPARE(canvas.focusVisibility(fit), HistoryFocusVisibility::ScrollRequired);
    QVERIFY(canvas.revealFocus(fit, false));
    QVERIFY(canvas.scaleX() < zoomed.horizontalScale);
    QVERIFY(canvas.scaleY() < zoomed.verticalScale);
    QCOMPARE(canvas.focusVisibility(fit), HistoryFocusVisibility::Visible);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(fixture.runtime().documentVersion(), editedVersion);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), editedModel);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    resizeCanvasWindow(canvas, originalSize.toSize());
    QVERIFY(canvas.setViewScale(originalView.horizontalScale, originalView.verticalScale));
    QVERIFY(canvas.centerAt(originalView.centerTick, originalView.centerKeyIndex));
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    historyManager->undo();
    QCOMPARE(first->localStart(), 480);
    QCOMPARE(second->localStart(), 1200);
    QCOMPARE(first->keyIndex(), 60);
    QCOMPARE(second->keyIndex(), 62);
    QVERIFY(!historyManager->canUndo());
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, fixture.pointFor(240, 64));
    QVERIFY(appStatus->selectedNotes.get().isEmpty());
    canvas.setEditMode(ClipEditorGlobal::IntervalSelect);
    selectRange(64, 63);
    QVERIFY(!historyManager->canUndo());

    const auto beforeCompact = fixture.runtime().documentVersion();
    const auto contentBeforeCompact =
        TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    QVERIFY(canvas.setViewScale(0.2, 1.0));
    QCOMPARE(canvas.scaleX(), 0.2);
    QVERIFY(canvas.centerAt(1920, 60));
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    canvas.setEditMode(ClipEditorGlobal::Select);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, fixture.pointFor(3600, 65));
    QVERIFY(appStatus->selectedNotes.get().isEmpty());
    selectRange(64, 58);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(fixture.runtime().documentVersion(), beforeCompact);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), contentBeforeCompact);
    QVERIFY(!historyManager->canUndo());
}
