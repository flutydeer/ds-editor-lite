#include "tst_native_desktop.h"
#include "PianoEditorFixture.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/GuiAppFixture.h"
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
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorCanvasItem.h"

#include <lite/History/ActionSequence.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QCursor>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTouchEvent>
#include <QPointingDevice>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>

using NativePiano::ExistingNoteFixture;
using NativePiano::PianoCanvasWindow;
using NativePiano::resizeCanvasWindow;

void NativeDesktopTests::noteDrawingCommitsAndUndoUpdatesInteraction_data() {
    QTest::addColumn<bool>("doubleClick");
    QTest::addColumn<bool>("touch");
    QTest::newRow("draw-tool") << false << false;
    QTest::newRow("select-tool-double-click") << true << false;
    QTest::newRow("touch-draw-tool") << false << true;
}

void NativeDesktopTests::noteDrawingCommitsAndUndoUpdatesInteraction() {
    QFETCH(bool, doubleClick);
    QFETCH(bool, touch);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    auto &context = *fixture.context;
    auto &runtime = *context.m_coreRuntime;
    const auto command = [&] {
        return Automation::CommandContext{.expected = runtime.documentVersion(),
                                          .source = Automation::InvocationSource::Test};
    };
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.length = 3840;
    clipDraft.properties.clipLen = 3840;
    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Note drawing");
    trackDraft.clips.append(clipDraft);
    QVERIFY(runtime.project().insertTrack(command(), 0, trackDraft));
    auto *track = context.m_appModel->tracks().first();
    QCOMPARE(track->clips().count(), 1);
    auto *clip = dynamic_cast<SingingClip *>(*track->clips().begin());
    QVERIFY(clip);
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    appStatus->pianoRollQuantize = 16;
    appStatus->pianoRollQuantizeEnabled = true;
    historyManager->reset();

    QString backendError;
    PianoCanvasWindow surface;
    auto &canvas = *surface.canvas;
    canvas.setDataContext(clip);
    canvas.setEditMode(doubleClick ? ClipEditorGlobal::Select : ClipEditorGlobal::DrawNote);
    const auto detach = qScopeGuard([&] {
        canvas.setDataContext(nullptr);
        clipController->setClip(nullptr);
    });
    connect(&canvas, &EditorCanvasItem::backendFailed, &canvas,
            [&](const QString &reason) { backendError = reason; });
    QSignalSpy submitted(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy renderFailed(&canvas, &EditorCanvasItem::backendFailed);
    surface.resize(900, 500);
    surface.show();
    surface.requestActivate();
    canvas.forceActiveFocus();
    QTRY_VERIFY(!submitted.isEmpty() || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QVERIFY(renderFailed.isEmpty());
    QVERIFY(canvas.setViewScale(1.0, 1.0));
    QVERIFY(canvas.centerAt(1920, 60));
    QTRY_VERIFY(canvas.startTick() < 480 && canvas.endTick() > 1080);
    const auto pointForTick = [&](const double tick) {
        return QPoint(qRound((tick - canvas.startTick()) * canvas.width() /
                             (canvas.endTick() - canvas.startTick())),
                      canvas.height() / 2);
    };
    const auto press = pointForTick(540);
    const auto release = pointForTick(1020);
    QVERIFY(canvas.boundingRect().toRect().contains(press));
    QVERIFY(canvas.boundingRect().toRect().contains(release));
    auto *touchDevice = QTest::createTouchDevice();
    auto touchSequence = QTest::touchEvent(canvas.window(), touchDevice, false);
    const auto stopPointer = qScopeGuard([&] {
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(&surface, &deactivate);
    });
    const auto before = runtime.documentVersion();
    if (!touch && !doubleClick) {
        enum class Interruption { Escape, HideWindow, RemoveFromScene, ChangeClip };
        for (const auto interruption : {Interruption::Escape, Interruption::HideWindow,
                                        Interruption::RemoveFromScene, Interruption::ChangeClip}) {
            auto *owner = &surface;
            QTest::mousePress(owner, Qt::LeftButton, {}, press);
            QMouseEvent move(QEvent::MouseMove, release, canvas.mapToGlobal(release), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(owner, &move);
            QVERIFY(editSessionManager->hasActiveTransaction());
            switch (interruption) {
                case Interruption::Escape:
                    QTest::keyClick(owner, Qt::Key_Escape);
                    break;
                case Interruption::HideWindow:
                    owner->hide();
                    break;
                case Interruption::RemoveFromScene:
                    canvas.setParentItem(nullptr);
                    break;
                case Interruption::ChangeClip:
                    canvas.setDataContext(nullptr);
                    break;
            }
            QTest::mouseRelease(owner, Qt::LeftButton, {}, release);
            QVERIFY(!editSessionManager->hasActiveTransaction());
            QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
            QCOMPARE(clip->notes().count(), 0);
            QCOMPARE(runtime.documentVersion(), before);
            QVERIFY(!historyManager->canUndo());
            if (interruption == Interruption::HideWindow) {
                owner->show();
                owner->raise();
                owner->requestActivate();
                QTRY_VERIFY(owner->isActive());
            }
            if (interruption == Interruption::RemoveFromScene)
                canvas.setParentItem(owner->contentItem());
            if (interruption == Interruption::ChangeClip)
                canvas.setDataContext(clip);
            QVERIFY(canvas.centerAt(1920, 60));
            canvas.forceActiveFocus();
        }
    }
    const auto beforePreviewFrame = submitted.size();
    if (touch) {
        touchSequence.press(0, press).commit();
        touchSequence.move(0, release).commit();
    } else {
        if (doubleClick)
            QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, press, 1);
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press, 1);
        QMouseEvent move(QEvent::MouseMove, QPointF(release), QPointF(canvas.mapToGlobal(release)),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas.window(), &move);
    }
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    const auto preview = appStatus->pianoRollNoteEditPreview.get().first();
    QCOMPARE(preview.rStart, 480);
    QCOMPARE(preview.length, 480);
    QCOMPARE(preview.keyIndex, 60);
    QCOMPARE(clip->notes().count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editSessionManager->hasActiveTransaction());
    QTRY_VERIFY(submitted.size() > beforePreviewFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));

    const auto beforeCommitFrame = submitted.size();
    if (touch)
        touchSequence.release(0, release).commit();
    else
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
    QCOMPARE(clip->notes().count(), 1);
    const auto *note = *clip->notes().begin();
    const auto noteId = note->id();
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->length(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    const auto *entry = historyManager->nextUndoEntry();
    QVERIFY(entry);
    QVERIFY(entry->focusTransition());
    const auto focus = entry->focusTransition()->after;
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    QTRY_VERIFY(submitted.size() > beforeCommitFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    canvas.setEditMode(ClipEditorGlobal::Select);
    QVERIFY(runtime.windowId());
    const Automation::GuiDocumentCommandContext selectionContext{
        .documentId = runtime.documentVersion().documentId,
        .expectedRevision = runtime.documentVersion().revision,
        .windowId = *runtime.windowId(),
        .source = Automation::InvocationSource::Test};
    QVERIFY(
        runtime.facade().setSelectedNotes(selectionContext, Automation::ClipId(clip->id()), {}));
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, pointForTick(720));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{noteId});

    const auto beforeUndoFrame = submitted.size();
    QVERIFY(runtime.history().undo(command()));
    QCOMPARE(clip->notes().count(), 0);
    QVERIFY(!historyManager->canUndo());
    QTRY_VERIFY(submitted.size() > beforeUndoFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, pointForTick(720));
    QVERIFY(appStatus->selectedNotes.get().isEmpty());

    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    QVERIFY(canvas.centerAt(1920, 90));
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::ScrollRequired);
    QVERIFY(canvas.revealFocus(focus, false));
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    QCOMPARE(clip->notes().count(), 0);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(canvas.centerAt(1920, 60));

    const auto beforeRedoFrame = submitted.size();
    QVERIFY(runtime.history().redo(command()));
    QVERIFY(clip->findNoteById(noteId));
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    QTRY_VERIFY(submitted.size() > beforeRedoFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, pointForTick(720));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{noteId});
    QCOMPARE(runtime.documentVersion().revision, before.revision + 3);
    QVERIFY(renderFailed.isEmpty());
}

void NativeDesktopTests::noteDragKeepsScrollingUntilTheGestureEnds_data() {
    QTest::addColumn<bool>("vertical");
    QTest::newRow("horizontal") << false;
    QTest::newRow("vertical") << true;
}

void NativeDesktopTests::noteDragKeepsScrollingUntilTheGestureEnds() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    QFETCH(bool, vertical);
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    const auto before = fixture.runtime().documentVersion();
    const auto original = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto initialStart = canvas.startTick();
    const auto press = fixture.pointFor(720, 60);
    const auto edge = vertical ? QPoint(press.x(), qFloor(canvas.height()) - 2)
                               : QPoint(qFloor(canvas.width()) - 2, press.y());
    const auto scrollPosition = [&] {
        return vertical ? canvas.scrollOffset().y() : canvas.startTick();
    };
    for (const bool commit : {false, true}) {
        QVERIFY(canvas.centerAt(1920, 60));
        fixture.hoverAt(press);
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
        QCursor::setPos(canvas.mapToGlobal(edge).toPoint());
        QTest::mouseMove(canvas.window(), edge);
        QVERIFY(editSessionManager->hasActiveTransaction());
        QCOMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
        const auto firstPreview = appStatus->pianoRollNoteEditPreview.get().first();
        const auto afterMove = scrollPosition();
        QTRY_VERIFY_WITH_TIMEOUT([&] {
            const auto previews = appStatus->pianoRollNoteEditPreview.get();
            return scrollPosition() > afterMove && previews.size() == 1 &&
                   (vertical ? previews.first().keyIndex < firstPreview.keyIndex
                             : previews.first().rStart > firstPreview.rStart);
        }(), 3000);
        const auto preview = appStatus->pianoRollNoteEditPreview.get().first();
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), original);
        if (!commit)
            QTest::keyClick(canvas.window(), Qt::Key_Escape);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, edge);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
        const auto *note = fixture.clip->findNoteById(fixture.noteId);
        QVERIFY(note);
        if (!commit) {
            QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), original);
            QVERIFY(!historyManager->canUndo());
            if (!vertical)
                QCOMPARE(canvas.startTick(), initialStart);
        } else if (vertical) {
            QCOMPARE(note->localStart(), 480);
            QVERIFY(note->keyIndex() <= preview.keyIndex);
        } else {
            QVERIFY(note->localStart() >= preview.rStart);
            QCOMPARE(note->keyIndex(), 60);
        }
        QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + (commit ? 1 : 0));
        const auto stoppedAt = scrollPosition();
        QVERIFY(!QTest::qWaitFor([&] { return scrollPosition() != stoppedAt; }, 80));
    }
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::ctrlDraggingANoteCopiesTheSelection_data() {
    QTest::addColumn<bool>("heldBeforePress");
    QTest::newRow("held-before-press") << true;
    QTest::newRow("pressed-during-drag") << false;
}

void NativeDesktopTests::ctrlDraggingANoteCopiesTheSelection() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    QFETCH(bool, heldBeforePress);
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    QVERIFY(canvas.setViewScale(2, 1));
    QVERIFY(canvas.centerAt(960, 60));
    auto *note = fixture.clip->findNoteById(fixture.noteId);
    QVERIFY(note);
    const auto press = fixture.pointFor(720, 60);
    const auto release = fixture.pointFor(1200, 62);
    QVERIFY(canvas.boundingRect().toRect().contains(press));
    QVERIFY(canvas.boundingRect().toRect().contains(release));
    const auto before = fixture.runtime().documentVersion();
    const auto original = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);

    if (heldBeforePress) {
        const auto stationary = fixture.pointFor(600, 60);
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, stationary);
        QTest::keyPress(canvas.window(), Qt::Key_Control);
        for (const auto &preview : appStatus->pianoRollNoteEditPreview.get()) {
            QCOMPARE(preview.rStart, 480);
            QCOMPARE(preview.keyIndex, 60);
        }
        QTest::keyRelease(canvas.window(), Qt::Key_Control);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, stationary);
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), original);
        QVERIFY(!historyManager->canUndo());
    }
    const auto modifiers = heldBeforePress ? Qt::ControlModifier : Qt::NoModifier;
    QTest::mousePress(canvas.window(), Qt::LeftButton, modifiers, press);
    if (heldBeforePress) {
        QMouseEvent move(QEvent::MouseMove, release, canvas.mapToGlobal(release), Qt::NoButton,
                         Qt::LeftButton, Qt::ControlModifier);
        QApplication::sendEvent(canvas.window(), &move);
    } else {
        QTest::mouseMove(canvas.window(), release);
        QCOMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
        QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().id, fixture.noteId);
        QTest::keyPress(canvas.window(), Qt::Key_Control);
    }
    auto releaseControl = qScopeGuard([&] {
        if (!heldBeforePress)
            QTest::keyRelease(canvas.window(), Qt::Key_Control);
    });
    const auto preview = appStatus->pianoRollNoteEditPreview.get();
    QCOMPARE(preview.size(), 1);
    QVERIFY(preview.first().id < 0);
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().rStart, 960);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().keyIndex, 62);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), original);

    QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::ControlModifier, release);
    if (!heldBeforePress)
        QTest::keyRelease(canvas.window(), Qt::Key_Control);
    releaseControl.dismiss();
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QCOMPARE(fixture.clip->notes().count(), 2);
    // The copies replace the selection, so the next gesture grabs them.
    QCOMPARE(appStatus->selectedNotes.get().size(), 1);
    const auto copyId = appStatus->selectedNotes.get().first();
    QVERIFY(copyId != fixture.noteId);
    const auto *copy = fixture.clip->findNoteById(copyId);
    QVERIFY(copy);
    QCOMPARE(copy->localStart(), 960);
    QCOMPARE(copy->length(), 480);
    QCOMPARE(copy->keyIndex(), 62);

    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(fixture.clip->notes().count(), 1);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), original);
}

void NativeDesktopTests::noteMoveCanBeCanceledAndThenCommitted() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize(38400);
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    QVERIFY(canvas.setViewScale(2, 1));
    QVERIFY(canvas.centerAt(960, 60));
    auto *note = fixture.clip->findNoteById(fixture.noteId);
    QVERIFY(note);
    const auto press = fixture.pointFor(720, 60);
    const auto release = fixture.pointFor(1200, 62);
    QVERIFY(canvas.boundingRect().toRect().contains(press));
    QVERIFY(canvas.boundingRect().toRect().contains(release));
    auto before = fixture.runtime().documentVersion();
    fixture.hoverAt(press);
    QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
    QTest::mouseMove(canvas.window(), release);
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    const auto preview = appStatus->pianoRollNoteEditPreview.get().first();
    QCOMPARE(preview.rStart, 960);
    QCOMPARE(preview.keyIndex, 62);
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.runtime().documentVersion(), before);
    const auto pageStart = canvas.startTick();
    const auto nextPagePosition = canvas.endTick() + 120;
    QVERIFY(nextPagePosition < fixture.clip->length());
    canvas.setAutoPageTurn(true);
    canvas.setPlaybackPosition(nextPagePosition);
    QCOMPARE(canvas.startTick(), pageStart);
    canvas.setAutoPageTurn(false);
    QTest::keyClick(canvas.window(), Qt::Key_Escape);
    QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;

    const auto regionFor = [&](const QImage &frame, const QPoint &point) {
        const QPoint pixel(qRound(point.x() * double(frame.width()) / canvas.width()),
                           qRound(point.y() * double(frame.height()) / canvas.height()));
        return QRect(pixel - QPoint(1, 1), QSize(3, 3));
    };
    const auto originalModel = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto originalFrame = canvas.window()->grabWindow();
    QVERIFY(!originalFrame.isNull());
    const auto originalRegion = regionFor(originalFrame, fixture.pointFor(840, 60));
    const auto movedRegion = regionFor(originalFrame, fixture.pointFor(1320, 62));
    QVERIFY(originalFrame.rect().contains(originalRegion));
    QVERIFY(originalFrame.rect().contains(movedRegion));
    const auto originalNote = originalFrame.copy(originalRegion);
    const auto destination = originalFrame.copy(movedRegion);

    // The note must stay painted and selectable after resizing the viewport.
    {
        const auto originalSize = canvas.size();
        const auto originalView = canvas.viewState();
        const auto selected = appStatus->selectedNotes.get();
        resizeCanvasWindow(canvas, originalSize.toSize() - QSize(180, 120));
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        const auto resized = canvas.window()->grabWindow();
        QVERIFY(!resized.isNull());
        QCOMPARE(resized.size(),
                 (canvas.size() * canvas.window()->effectiveDevicePixelRatio()).toSize());
        QVERIFY(resized.size() != originalFrame.size());
        const auto resizedNoteRegion = regionFor(resized, fixture.pointFor(840, 60));
        QVERIFY(resized.rect().contains(resizedNoteRegion));
        QCOMPARE(resized.copy(resizedNoteRegion), originalNote);
        QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, fixture.pointFor(720, 60));
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
        resizeCanvasWindow(canvas, originalSize.toSize());
        QVERIFY(canvas.setViewScale(originalView.horizontalScale, originalView.verticalScale));
        QVERIFY(canvas.centerAt(originalView.centerTick, originalView.centerKeyIndex));
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(appStatus->selectedNotes.get(), selected);
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), originalModel);
        QVERIFY(!historyManager->canUndo());
        const auto restored = canvas.window()->grabWindow();
        QCOMPARE(restored.size(), originalFrame.size());
        QCOMPARE(restored.copy(originalRegion), originalNote);
        QCOMPARE(restored.copy(movedRegion), destination);
    }

    // Trimming the clip hides the note but leaves the rest of the viewport unchanged.
    {
        const auto keptRegion = regionFor(originalFrame, fixture.pointFor(1320, 64));
        QVERIFY(originalFrame.rect().contains(keptRegion));
        QVERIFY(fixture.runtime().project().resizeClipLeft(
            fixture.command(), Automation::ClipId(fixture.clip->id()), 960));
        QCOMPARE(fixture.clip->clipStart(), 960);
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        QImage trimmedFrame;
        QTRY_VERIFY(!(trimmedFrame = canvas.window()->grabWindow()).isNull() &&
                    trimmedFrame.copy(originalRegion) != originalNote);
        QCOMPARE(trimmedFrame.copy(keptRegion), originalFrame.copy(keptRegion));
        QVERIFY(fixture.runtime().history().undo(fixture.command()));
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        QTRY_COMPARE(canvas.window()->grabWindow().copy(originalRegion), originalNote);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), originalModel);
        QVERIFY(!historyManager->canUndo());
        before = fixture.runtime().documentVersion();
    }
    QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
    QTest::mouseMove(canvas.window(), release);
    QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
    QCOMPARE(note->localStart(), 960);
    QCOMPARE(note->keyIndex(), 62);
    QCOMPARE(note->length(), 480);
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QImage movedFrame;
    QTRY_VERIFY(!(movedFrame = canvas.window()->grabWindow()).isNull() &&
                movedFrame.copy(originalRegion) != originalNote);
    QVERIFY(movedFrame.copy(movedRegion) != destination);
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QVERIFY(!historyManager->canUndo());
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QImage restoredFrame;
    QTRY_VERIFY((restoredFrame = canvas.window()->grabWindow()).copy(originalRegion) ==
                originalNote);
    QCOMPARE(restoredFrame.copy(movedRegion), destination);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, fixture.pointFor(1600, 70));
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
    const auto afterEditing = fixture.runtime().documentVersion();
    canvas.setAutoPageTurn(true);
    QTRY_VERIFY2(canvas.startTick() > pageStart && canvas.startTick() <= nextPagePosition &&
                     canvas.endTick() >= nextPagePosition,
                 qPrintable(QStringLiteral("Playback %1, viewport %2..%3, previous start %4")
                                .arg(nextPagePosition)
                                .arg(canvas.startTick())
                                .arg(canvas.endTick())
                                .arg(pageStart)));
    const auto beforeFollowing = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto beforeJump = canvas.endTick();
    const auto distantPosition = beforeJump + 2 * (beforeJump - canvas.startTick());
    QVERIFY(distantPosition < fixture.clip->length());
    canvas.setPlaybackPosition(distantPosition);
    QTRY_VERIFY(canvas.startTick() > beforeJump && canvas.startTick() <= distantPosition &&
                canvas.endTick() >= distantPosition);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    canvas.setPlaybackPosition(480);
    QTRY_VERIFY(canvas.startTick() <= 480 && canvas.endTick() >= 480);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeFollowing);
    QCOMPARE(fixture.runtime().documentVersion(), afterEditing);
    QCOMPARE(note->localStart(), 480);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::noteResizeUndoRestoresTheHitRegion_data() {
    QTest::addColumn<bool>("leftEdge");
    QTest::addColumn<bool>("touch");
    QTest::addColumn<bool>("joint");
    QTest::addColumn<bool>("cancel");
    QTest::newRow("left-edge") << true << false << false << false;
    QTest::newRow("right-edge") << false << false << false << false;
    QTest::newRow("touch-left-handle") << true << true << false << false;
    QTest::newRow("touch-right-handle") << false << true << false << false;
    QTest::newRow("joint-left") << true << false << true << false;
    QTest::newRow("joint-right") << false << false << true << false;
    QTest::newRow("joint-cancel") << false << false << true << true;
}

void NativeDesktopTests::noteResizeUndoRestoresTheHitRegion() {
    QFETCH(bool, leftEdge);
    QFETCH(bool, touch);
    QFETCH(bool, joint);
    QFETCH(bool, cancel);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    auto *note = fixture.clip->findNoteById(fixture.noteId);
    QVERIFY(note);
    const Note *neighbor = nullptr;
    if (joint) {
        Automation::NoteDraftDto draft;
        draft.localStart = leftEdge ? 0 : 960;
        draft.length = 480;
        draft.keyIndex = 64;
        draft.lyric = QStringLiteral("li");
        draft.language = QStringLiteral("eng");
        const auto inserted = fixture.runtime().notes().insertNotes(
            fixture.command(), Automation::ClipId(fixture.clip->id()), {draft});
        QVERIFY(inserted && !inserted.get().affectedObjects.isEmpty());
        neighbor = fixture.clip->findNoteById(inserted.get().affectedObjects.first().value);
        QVERIFY(neighbor);
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        historyManager->reset();
    }
    auto *touchDevice = QTest::createTouchDevice();
    auto touchSequence = QTest::touchEvent(canvas.window(), touchDevice, false);
    const auto cancelPointer = qScopeGuard([&] {
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(canvas.window(), &deactivate);
    });
    if (touch) {
        const auto center = fixture.pointFor(720, 60);
        touchSequence.press(0, center).commit();
        touchSequence.release(0, center).commit();
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        // A mouse can reclaim hover between the selection tap and the next
        // contact on a hybrid device. The finger still owns its resize handle.
        QTest::mouseMove(canvas.window(), fixture.pointFor(720, 64));
    }
    const auto inset = touch ? -5 : 2;
    const auto edgeOffset = QPoint(leftEdge ? inset : -inset, 0);
    const auto press = fixture.pointFor(leftEdge ? 480 : 960, 60) + edgeOffset;
    // Left resizing snaps down, so finish inside the requested grid cell.
    const auto release = fixture.pointFor(leftEdge ? 240 : 1200, 60) + QPoint(leftEdge ? 2 : -2, 0);
    QVERIFY(canvas.boundingRect().toRect().contains(press));
    QVERIFY(canvas.boundingRect().toRect().contains(release));
    const auto before = fixture.runtime().documentVersion();
    const auto beforeProject = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    if (touch) {
        touchSequence.press(0, press).commit();
        touchSequence.move(0, release).commit();
    } else {
        fixture.hoverAt(press);
        QTRY_COMPARE(canvas.cursor().shape(), Qt::SizeHorCursor);
        QTest::mousePress(canvas.window(), Qt::LeftButton, joint ? Qt::ShiftModifier : Qt::NoModifier,
                          press);
        QTest::mouseMove(canvas.window(), release);
    }
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), joint ? 2 : 1);
    const auto previews = appStatus->pianoRollNoteEditPreview.get();
    const auto previewFor = [&](int noteId) {
        for (const auto &preview : previews)
            if (preview.id == noteId)
                return preview;
        return AppStatus::NoteEditPreview{};
    };
    const auto preview = previewFor(fixture.noteId);
    QCOMPARE(preview.id, fixture.noteId);
    QCOMPARE(preview.rStart, leftEdge ? 240 : 480);
    QCOMPARE(preview.length, 720);
    if (neighbor) {
        const auto neighborPreview = previewFor(neighbor->id());
        QCOMPARE(neighborPreview.id, neighbor->id());
        QCOMPARE(neighborPreview.rStart, leftEdge ? 0 : 1200);
        QCOMPARE(neighborPreview.length, 240);
        QCOMPARE(neighborPreview.keyIndex, 64);
        QCOMPARE(neighbor->localStart(), leftEdge ? 0 : 960);
        QCOMPARE(neighbor->length(), 480);
    }
    QCOMPARE(note->length(), 480);
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeProject);
    if (cancel) {
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(canvas.window(), &deactivate);
    }
    if (touch)
        touchSequence.release(0, release).commit();
    else
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    if (cancel) {
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeProject);
        QVERIFY(!historyManager->canUndo());
        fixture.waitForFrame();
        return;
    }
    QCOMPARE(note->length(), 720);
    QCOMPARE(note->localStart(), leftEdge ? 240 : 480);
    if (neighbor) {
        QCOMPARE(neighbor->localStart(), leftEdge ? 0 : 1200);
        QCOMPARE(neighbor->length(), 240);
    }
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    const auto committedProject = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    const auto extendedArea = fixture.pointFor(leftEdge ? 360 : 1080, 60);
    const auto vacatedNeighborArea = fixture.pointFor(leftEdge ? 360 : 1080, 64);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, extendedArea);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
    if (neighbor) {
        QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, vacatedNeighborArea);
        QVERIFY(appStatus->selectedNotes.get().isEmpty());
    }
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeProject);
    QCOMPARE(note->length(), 480);
    QCOMPARE(note->localStart(), 480);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    if (neighbor) {
        QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, vacatedNeighborArea);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{neighbor->id()});
    }
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, extendedArea);
    QVERIFY(appStatus->selectedNotes.get().isEmpty());
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    if (joint) {
        QVERIFY(fixture.runtime().history().redo(fixture.command()));
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), committedProject);
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, vacatedNeighborArea);
        QVERIFY(appStatus->selectedNotes.get().isEmpty());
        QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, extendedArea);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
    }
}
