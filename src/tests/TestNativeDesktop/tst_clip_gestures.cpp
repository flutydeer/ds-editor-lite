#include "tst_native_desktop.h"
#include "TrackEditorFixture.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/EditorContextMenus.h"

#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Inference/EditSessionManager.h"
#include <lite/GUI/Controls/Toast.h>
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "UI/Views/Common/EditorTouchGesture.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"

#include <lite/History/ActionSequence.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QMouseEvent>
#include <QHoverEvent>
#include <QContextMenuEvent>
#include <QCursor>
#include <QJsonArray>
#include <QPointer>
#include <QScopeGuard>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTouchEvent>
#include <QWindow>
#include <QWheelEvent>
#include <QtTest/QTest>

#include <cmath>
#include <numbers>

using NativeTracks::TrackFixture;
using NativeTracks::moveWithButton;

void NativeDesktopTests::clipDragCommitsAcrossTracksAndUndoRestoresView_data() {
    QTest::addColumn<bool>("useTouch");
    QTest::newRow("mouse") << false;
    QTest::newRow("touch") << true;
}

void NativeDesktopTests::clipDragCommitsAcrossTracksAndUndoRestoresView() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    QFETCH(bool, useTouch);
    QString backendError;
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    connect(&canvas, &EditorCanvasItem::backendFailed, &canvas,
            [&](const QString &reason) { backendError = reason; });
    QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty() || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTRY_VERIFY(canvas.window()->isActive());
    QVERIFY(failed.isEmpty());
    const auto before = fixture.runtime().documentVersion();
    const auto press = fixture.point(960, 0);
    const auto release = fixture.point(1440, 1);
    QVERIFY(canvas.boundingRect().contains(press));
    QVERIFY(canvas.boundingRect().contains(release));
    auto *device = QTest::createTouchDevice();
    TestSupport::TrackTouchSequence touch(canvas, device);
    bool touchPressed = false;
    QPoint lastTouchPoint = press;
    const auto cancelTouch = [&] {
        QTouchEvent cancel(QEvent::TouchCancel, device);
        cancel.setAccepted(false);
        QApplication::sendEvent(&canvas, &cancel);
        touch.release(0, lastTouchPoint).commit();
        touchPressed = false;
        return cancel.isAccepted();
    };
    const auto releaseTouch = qScopeGuard([&] {
        if (touchPressed)
            cancelTouch();
    });
    const auto pressPointer = [&] {
        if (useTouch) {
            lastTouchPoint = press;
            touch.press(0, press).commit();
            touchPressed = true;
        } else {
            TestSupport::trackMousePress(&canvas, Qt::LeftButton, Qt::AltModifier, press);
        }
    };
    const auto movePointer = [&] {
        if (useTouch) {
            lastTouchPoint = release;
            touch.move(0, release).commit();
        } else {
            moveWithButton(canvas, release, Qt::AltModifier);
        }
    };
    const auto releasePointer = [&] {
        if (useTouch) {
            touch.release(0, release).commit();
            touchPressed = false;
        } else {
            TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, release);
        }
    };
    if (useTouch) {
        const auto original =
            TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
        const auto startTick = canvas.startTick();
        const auto panEnd = press - QPoint(40, 0);
        QVERIFY(canvas.boundingRect().contains(panEnd));
        pressPointer();
        lastTouchPoint = panEnd;
        touch.move(0, panEnd).commit();
        QTRY_VERIFY(canvas.startTick() > startTick);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), original);
        QVERIFY(cancelTouch());
        QVERIFY(canvas.centerAt(1920, 0.5));
        touch.press(0, press).commit();
        touch.release(0, press).commit();
        QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
        QCOMPARE(fixture.runtime().documentVersion(), before);
        pressPointer();
        movePointer();
        QTRY_VERIFY(editSessionManager->hasActiveTransaction());
        QVERIFY(cancelTouch());
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), original);
        QVERIFY(!historyManager->canUndo());
    }
    pressPointer();
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    const auto previewFrame = frames.size();
    movePointer();
    QTRY_VERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.trackOfClip(), 0);
    QCOMPARE(fixture.clip()->start(), 480);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    const auto pageStart = canvas.startTick();
    const auto nextPagePosition = canvas.endTick() + 120;
    canvas.setAutoPageTurn(true);
    canvas.setPlaybackPosition(nextPagePosition);
    QCOMPARE(canvas.startTick(), pageStart);
    canvas.setAutoPageTurn(false);
    QTRY_VERIFY(frames.size() > previewFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));

    releasePointer();
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.trackOfClip(), 1);
    QCOMPARE(fixture.clip()->start(), 960);
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    const auto *entry = historyManager->nextUndoEntry();
    QVERIFY(entry && entry->focusTransition());
    QCOMPARE(canvas.focusVisibility(entry->focusTransition()->after),
             HistoryFocusVisibility::Visible);
    const auto focus = entry->focusTransition()->after;
    const auto editedVersion = fixture.runtime().documentVersion();
    const auto editedModel = TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    const auto originalSize = canvas.size();
    const auto originalView = canvas.viewState();
    auto fitFrame = frames.size();
    fixture.host->resize(qRound(originalSize.width()), 200);
    QVERIFY(canvas.setViewScale(32.0, 8.0));
    QVERIFY(canvas.centerAt(1440, 1));
    QTRY_VERIFY(frames.size() > fitFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    const auto zoomed = canvas.viewState();
    QVERIFY(canvas.revealFocus(focus, false));
    QCOMPARE(canvas.viewState(), zoomed);
    auto fit = focus;
    fit.revealMode = FocusRevealMode::FitAll;
    QCOMPARE(canvas.focusVisibility(fit), HistoryFocusVisibility::ScrollRequired);
    fitFrame = frames.size();
    QVERIFY(canvas.revealFocus(fit, false));
    QVERIFY(canvas.scaleX() < zoomed.horizontalScale);
    QVERIFY(canvas.scaleY() < zoomed.verticalScale);
    QCOMPARE(canvas.focusVisibility(fit), HistoryFocusVisibility::Visible);
    QTRY_VERIFY(frames.size() > fitFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QCOMPARE(fixture.runtime().documentVersion(), editedVersion);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), editedModel);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    fitFrame = frames.size();
    fixture.host->resize(originalSize.toSize());
    QVERIFY(canvas.setViewScale(originalView.horizontalScale, originalView.verticalScale));
    QVERIFY(canvas.centerAt(originalView.centerTick, originalView.centerTrackIndex));
    QTRY_VERIFY(frames.size() > fitFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    auto frameCount = frames.size();
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(fixture.trackOfClip(), 0);
    QCOMPARE(fixture.clip()->start(), 480);
    QVERIFY(!historyManager->canUndo());
    QTRY_VERIFY(frames.size() > frameCount || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});

    frameCount = frames.size();
    QVERIFY(fixture.runtime().history().redo(fixture.command()));
    QCOMPARE(fixture.trackOfClip(), 1);
    QCOMPARE(fixture.clip()->start(), 960);
    QTRY_VERIFY(frames.size() > frameCount || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(1440, 1));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 3);
    frameCount = frames.size();
    QVERIFY(fixture.runtime().project().moveTracks(
        fixture.command(), {Automation::TrackId(fixture.secondTrackId)}, 0));
    QCOMPARE(fixture.trackOfClip(), 0);
    QTRY_VERIFY(frames.size() > frameCount || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    appStatus->selectedClips = {};
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(1440, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    frameCount = frames.size();
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(fixture.trackOfClip(), 1);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), editedModel);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    QTRY_VERIFY(frames.size() > frameCount || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    appStatus->selectedClips = {};
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(1440, 1));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    QVERIFY(failed.isEmpty());
    const auto afterEditing = fixture.runtime().documentVersion();
    canvas.setAutoPageTurn(true);
    QTRY_VERIFY(canvas.startTick() > pageStart && canvas.startTick() <= nextPagePosition &&
                canvas.endTick() >= nextPagePosition);
    canvas.setPlaybackPosition(480);
    QTRY_VERIFY(canvas.startTick() <= 480 && canvas.endTick() >= 480);
    QCOMPARE(fixture.runtime().documentVersion(), afterEditing);
    QCOMPARE(fixture.clip()->start(), 960);
}

void NativeDesktopTests::clipResizeCommitsOrCancels_data() {
    QTest::addColumn<bool>("leftEdge");
    QTest::newRow("extend-right-and-undo") << false;
    QTest::newRow("trim-left-and-cancel") << true;
}

void NativeDesktopTests::clipResizeCommitsOrCancels() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    QFETCH(bool, leftEdge);
    QString backendError;
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    connect(&canvas, &EditorCanvasItem::backendFailed, &canvas,
            [&](const QString &reason) { backendError = reason; });
    QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty() || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTRY_VERIFY(canvas.window()->isActive());
    const auto before = fixture.runtime().documentVersion();
    const auto press = fixture.point(leftEdge ? 481 : 1439, 0);
    const auto release = fixture.point(leftEdge ? 721 : 1679, 0);
    QVERIFY(canvas.boundingRect().contains(press));
    QVERIFY(canvas.boundingRect().contains(release));
    TestSupport::trackMousePress(&canvas, Qt::LeftButton, Qt::AltModifier, press);
    moveWithButton(canvas, release, Qt::AltModifier);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.clip()->clipStart(), 0);
    QCOMPARE(fixture.clip()->clipLen(), 960);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    if (leftEdge) {
        QTest::keyClick(canvas.window(), Qt::Key_Escape);
        TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, release);
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
    } else {
        TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, release);
        QCOMPARE(fixture.clip()->clipLen(), 1200);
        QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
        QVERIFY(fixture.runtime().history().undo(fixture.command()));
        QVERIFY(!historyManager->canUndo());
    }
    QCOMPARE(fixture.clip()->start(), 480);
    QCOMPARE(fixture.clip()->clipStart(), 0);
    QCOMPARE(fixture.clip()->clipLen(), 960);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::audioClipTrimAndMovePreserveTimeAnchors() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    TrackFixture fixture;
    QVERIFY(fixture.application.directory.isValid());
    const auto path = fixture.application.directory.filePath(QStringLiteral("stereo.wav"));
    QVector<float> samples(48000 * 2);
    for (int frame = 0; frame < 48000; ++frame) {
        const auto phase = 2.0 * std::numbers::pi * 440 * frame / 48000;
        const auto amplitude = frame < 4800 || frame >= 43200 ? 0.0f : 1.0f;
        samples[frame * 2] = amplitude * 0.2f * static_cast<float>(std::sin(phase));
        samples[frame * 2 + 1] = amplitude * 0.1f * static_cast<float>(std::cos(phase));
    }
    QVERIFY(TestSupport::writeWave(path, samples, 2));
    QVERIFY2(fixture.initialize(path), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    auto *audio = dynamic_cast<AudioClip *>(fixture.clip());
    QVERIFY(audio);
    QTRY_VERIFY(audio->audioInfo().frames == 48000 && !audio->audioInfo().peakCache.isEmpty() &&
                taskManager->tasks().isEmpty());
    QVERIFY(audio->hasRealTimeAnchor());
    QCOMPARE(audio->trimStartMs(), 0.0);
    QCOMPARE(audio->playLengthMs(), 1000.0);
    QCOMPARE(audio->materialLengthMs(), 1000.0);
    QCOMPARE(audio->start() + audio->clipStart(), 480);
    QCOMPARE(audio->clipLen(), 960);
    QString backendError;
    connect(&canvas, &EditorCanvasItem::backendFailed, &canvas,
            [&](const QString &reason) { backendError = reason; });
    QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty() || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTRY_VERIFY(canvas.window()->isActive());
    historyManager->reset();
    const auto beforeTempo = fixture.runtime().documentVersion();
    const auto modelBeforeTempo =
        TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    auto tempoFrame = frames.size();
    QVERIFY(fixture.runtime().timeline().setTempo(fixture.command(), 0, 60));
    QTRY_VERIFY(frames.size() > tempoFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QCOMPARE(audio->clipLen(), 480);
    QCOMPARE(audio->trimStartMs(), 0.0);
    QCOMPARE(audio->playLengthMs(), 1000.0);
    QCOMPARE(audio->materialLengthMs(), 1000.0);
    QCOMPARE(fixture.runtime().documentVersion().revision, beforeTempo.revision + 1);
    appStatus->selectedClips = {};
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(1200, 0));
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(720, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    tempoFrame = frames.size();
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QTRY_VERIFY(frames.size() > tempoFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel),
             modelBeforeTempo);
    QVERIFY(!historyManager->canUndo());
    const auto modelBeforeZoom =
        TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    const auto versionBeforeZoom = fixture.runtime().documentVersion();
    // The overview, individual peaks, and samples keep the same timeline hit target.
    for (const double scale : {2.0, 16.0, 512.0}) {
        const auto rendered = frames.size();
        QVERIFY(canvas.setViewScale(scale, 1));
        QVERIFY(canvas.centerAt(960, 0));
        canvas.requestFrame();
        QTRY_VERIFY(frames.size() > rendered || !backendError.isEmpty());
        QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
        QVERIFY(canvas.startTick() < 960 && canvas.endTick() > 960);
        appStatus->selectedClips = {};
        TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
        QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
        QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel),
                 modelBeforeZoom);
        QCOMPARE(fixture.runtime().documentVersion(), versionBeforeZoom);
        QVERIFY(!historyManager->canUndo());
    }
    const auto restoredFrame = frames.size();
    QVERIFY(canvas.setViewScale(2, 1));
    QVERIFY(canvas.centerAt(1920, 0.5));
    QTRY_VERIFY(frames.size() > restoredFrame);
    const auto before = fixture.runtime().documentVersion();
    const auto press = fixture.point(481, 0);
    const auto release = fixture.point(721, 0);
    TestSupport::trackMousePress(&canvas, Qt::LeftButton, Qt::AltModifier, press);
    moveWithButton(canvas, release, Qt::AltModifier);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(audio->trimStartMs(), 0.0);
    QCOMPARE(audio->playLengthMs(), 1000.0);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, release);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(audio->trimStartMs(), 250.0);
    QCOMPARE(audio->playLengthMs(), 750.0);
    QCOMPARE(audio->materialLengthMs(), 1000.0);
    QCOMPARE(audio->start() + audio->clipStart(), 720);
    QCOMPARE(audio->start() + audio->clipStart() + audio->clipLen(), 1440);
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    historyManager->undo();
    audio = dynamic_cast<AudioClip *>(fixture.clip());
    QVERIFY(audio);
    QCOMPARE(audio->trimStartMs(), 0.0);
    QCOMPARE(audio->playLengthMs(), 1000.0);
    QCOMPARE(audio->start() + audio->clipStart(), 480);
    QVERIFY(!historyManager->canUndo());

    const auto moveFrom = fixture.point(960, 0);
    const auto moveTo = fixture.point(1440, 1);
    TestSupport::trackMousePress(&canvas, Qt::LeftButton, Qt::NoModifier, moveFrom);
    moveWithButton(canvas, moveTo);
    const auto beforeMoveFrame = frames.size();
    TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, moveTo);
    QCOMPARE(fixture.trackOfClip(), 1);
    audio = dynamic_cast<AudioClip *>(fixture.clip());
    QVERIFY(audio);
    QCOMPARE(audio->start() + audio->clipStart(), 960);
    QCOMPARE(audio->trimStartMs(), 0.0);
    QCOMPARE(audio->playLengthMs(), 1000.0);
    QCOMPARE(audio->materialLengthMs(), 1000.0);
    QCOMPARE(audio->path(), path);
    QTRY_VERIFY(frames.size() > beforeMoveFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    const auto beforeUndoFrame = frames.size();
    historyManager->undo();
    QCOMPARE(fixture.trackOfClip(), 0);
    QCOMPARE(fixture.clip()->start() + fixture.clip()->clipStart(), 480);
    QVERIFY(!historyManager->canUndo());
    QTRY_VERIFY(frames.size() > beforeUndoFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::clipGroupDragCommitsAtomically_data() {
    QTest::addColumn<bool>("useTouch");
    QTest::newRow("mouse") << false;
    QTest::newRow("touch") << true;
}

void NativeDesktopTests::clipGroupDragCommitsAtomically() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    QFETCH(bool, useTouch);
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    // A second clip on the second row, plus a free third row for the block to travel into.
    Automation::ClipDraftDto secondDraft;
    secondDraft.properties.name = QStringLiteral("Movable peer");
    secondDraft.properties.start = 960;
    secondDraft.properties.length = 1920;
    secondDraft.properties.clipLen = 960;
    Automation::NoteDraftDto note;
    note.localStart = 120;
    note.length = 480;
    note.keyIndex = 62;
    note.lyric = QStringLiteral("lo");
    note.language = QStringLiteral("eng");
    secondDraft.notes = {note};
    QVERIFY(fixture.runtime().project().insertClips(
        fixture.command(), {
                               {Automation::TrackId(fixture.secondTrackId), secondDraft}
    }));
    Automation::TrackDraftDto third;
    third.name = QStringLiteral("Spare");
    QVERIFY(fixture.runtime().project().insertTracks(fixture.command(), 2, {third}));
    auto &model = *fixture.application.context->m_appModel;
    QCOMPARE(model.tracks().size(), 3);
    auto *firstClip = model.findClipById(fixture.clipId);
    auto *secondClip = *model.tracks().at(1)->clips().begin();
    QVERIFY(firstClip && secondClip);
    const auto secondClipId = secondClip->id();
    historyManager->reset();

    QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(canvas.window()->isActive());
    QVERIFY(failed.isEmpty());
    const auto before = fixture.runtime().documentVersion();
    const auto originalFirstStart = firstClip->start() + firstClip->clipStart();
    const auto originalSecondStart = secondClip->start() + secondClip->clipStart();

    auto *device = QTest::createTouchDevice();
    TestSupport::TrackTouchSequence touch(canvas, device);
    bool touchPressed = false;
    QPoint lastTouchPoint;
    const auto releaseTouch = qScopeGuard([&] {
        if (!touchPressed)
            return;
        QTouchEvent cancel(QEvent::TouchCancel, device);
        QApplication::sendEvent(&canvas, &cancel);
        touch.release(0, lastTouchPoint).commit();
    });

    const auto pressPointer = [&](const QPoint &point) {
        lastTouchPoint = point;
        if (useTouch) {
            touch.press(0, point).commit();
            touchPressed = true;
        } else {
            TestSupport::trackMousePress(&canvas, Qt::LeftButton, Qt::NoModifier, point);
        }
    };
    const auto movePointer = [&](const QPoint &point) {
        lastTouchPoint = point;
        if (useTouch) {
            touch.move(0, point).commit();
        } else {
            moveWithButton(canvas, point, Qt::AltModifier);
        }
    };
    const auto liftPointer = [&](const QPoint &point) {
        lastTouchPoint = point;
        if (useTouch) {
            touch.release(0, point).commit();
            touchPressed = false;
        } else {
            TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, point);
        }
    };

    const auto firstPoint = fixture.point(960, 0);
    // The peer spans [960, 1920], so its centre is the only safe place to grab the body: both
    // edges belong to the resize handles.
    const auto secondPoint = fixture.point(1440, 1);
    const auto target = fixture.point(1920, 2);
    QVERIFY(canvas.boundingRect().contains(firstPoint));
    QVERIFY(canvas.boundingRect().contains(secondPoint));
    QVERIFY(canvas.boundingRect().contains(target));

    if (useTouch) {
        // A finger has no modifier keys, so the block is built through the selection API; the press
        // on a selected clip must keep it, which is the behaviour under test.
        appStatus->selectedClips = QList<int>{fixture.clipId, secondClipId};
        // The canvas decides what a finger grabbed from its snapshots, so they have to catch up
        // with the selection before the press arrives.
        const auto selectedFrame = frames.size();
        canvas.requestFrame();
        QTRY_VERIFY(frames.size() > selectedFrame);
    } else {
        TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, firstPoint);
        TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::ControlModifier, secondPoint);
    }
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    QVERIFY(appStatus->selectedClips.get().contains(fixture.clipId));
    QVERIFY(appStatus->selectedClips.get().contains(secondClipId));

    const auto previewFrame = frames.size();
    pressPointer(secondPoint);
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    movePointer(target);
    // A finger press is held back until the finger travels, so the edit transaction is only open
    // once the stream has become a synthetic drag.
    QTRY_VERIFY(editSessionManager->hasActiveTransaction());
    QTRY_VERIFY(frames.size() > previewFrame);
    QCOMPARE(firstClip->start() + firstClip->clipStart(), originalFirstStart);
    QCOMPARE(secondClip->start() + secondClip->clipStart(), originalSecondStart);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    liftPointer(target);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    const auto firstDelta = firstClip->start() + firstClip->clipStart() - originalFirstStart;
    const auto secondDelta = secondClip->start() + secondClip->clipStart() - originalSecondStart;
    QCOMPARE(firstDelta, secondDelta);
    // The synthetic pointer position is quantized to whole pixels, so the applied delta may differ
    // from the requested one by a couple of pixels' worth of ticks.
    const auto tolerance =
        static_cast<int>(std::ceil((canvas.endTick() - canvas.startTick()) / canvas.width())) * 2;
    QVERIFY2(
        qAbs(firstDelta - 480) <= tolerance,
        qPrintable(
            QStringLiteral("block moved %1 ticks (tolerance %2)").arg(firstDelta).arg(tolerance)));
    int firstTrackIndex = -1;
    int secondTrackIndex = -1;
    QVERIFY(model.findClipById(fixture.clipId, firstTrackIndex));
    QVERIFY(model.findClipById(secondClipId, secondTrackIndex));
    QCOMPARE(firstTrackIndex, 1);
    QCOMPARE(secondTrackIndex, 2);
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    QVERIFY(historyManager->canUndo());

    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(firstClip->start() + firstClip->clipStart(), originalFirstStart);
    QCOMPARE(secondClip->start() + secondClip->clipStart(), originalSecondStart);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    QVERIFY(fixture.runtime().history().redo(fixture.command()));
    QCOMPARE(firstClip->start() + firstClip->clipStart(), originalFirstStart + firstDelta);
    QCOMPARE(secondClip->start() + secondClip->clipStart(), originalSecondStart + firstDelta);
}

void NativeDesktopTests::clipGroupTrimAndNudgeCommitAtomically() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    Automation::ClipDraftDto secondDraft;
    secondDraft.properties.name = QStringLiteral("Trim peer");
    secondDraft.properties.start = 1920;
    secondDraft.properties.length = 1920;
    secondDraft.properties.clipLen = 960;
    QVERIFY(fixture.runtime().project().insertClips(
        fixture.command(), {
                               {Automation::TrackId(fixture.secondTrackId), secondDraft}
    }));
    auto &model = *fixture.application.context->m_appModel;
    auto *firstClip = model.findClipById(fixture.clipId);
    auto *secondClip = *model.tracks().at(1)->clips().begin();
    QVERIFY(firstClip && secondClip);
    const auto secondClipId = secondClip->id();
    const auto originalFirstLen = firstClip->clipLen();
    const auto originalSecondLen = secondClip->clipLen();
    historyManager->reset();

    QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(canvas.window()->isActive());
    QVERIFY(failed.isEmpty());
    const auto overlappedPosition = fixture.point(960, 0);
    QVERIFY(canvas.contains(overlappedPosition));
    auto overlay = secondDraft;
    overlay.properties.name = QStringLiteral("Upper phrase");
    overlay.properties.start = 360;
    overlay.properties.clipStart = 120;
    const auto added = fixture.runtime().project().insertClips(
        fixture.command(), {{.trackId = Automation::TrackId(fixture.firstTrackId), .clip = overlay}});
    QVERIFY(added && added.get().affectedObjects.size() == 1);
    const auto upperId = added.get().affectedObjects.first().value;
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, overlappedPosition);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{upperId});
    QVERIFY(fixture.runtime().history().undo(fixture.command()));

    const auto before = fixture.runtime().documentVersion();
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, overlappedPosition);
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::ControlModifier, fixture.point(2400, 1));
    QCOMPARE(appStatus->selectedClips.get().size(), 2);

    // Drag the right edge of the peer: the whole block is trimmed by the same delta. The peer
    // spans [1920, 2880], so its right edge is the only handle to grab here.
    const auto rightEdge = fixture.point(1920 + 960, 1);
    const auto edge = rightEdge - QPoint(1, 0);
    const auto target = fixture.point(1920 + 960 + 240, 1);
    QVERIFY(canvas.boundingRect().contains(edge));
    QVERIFY(canvas.boundingRect().contains(target));
    const auto previewFrame = frames.size();
    TestSupport::trackMousePress(&canvas, Qt::LeftButton, Qt::NoModifier, edge);
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    moveWithButton(canvas, target, Qt::AltModifier);
    QTRY_VERIFY(frames.size() > previewFrame);
    QCOMPARE(secondClip->clipLen(), originalSecondLen);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, target);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    // The synthetic pointer position is quantized to whole pixels, so the applied delta may differ
    // from the requested one by a couple of pixels' worth of ticks.
    const auto tolerance =
        static_cast<int>(std::ceil((canvas.endTick() - canvas.startTick()) / canvas.width())) * 2;
    const auto firstTrim = firstClip->clipLen() - originalFirstLen;
    const auto secondTrim = secondClip->clipLen() - originalSecondLen;
    QCOMPARE(firstTrim, secondTrim);
    QVERIFY2(qAbs(firstTrim - 240) <= tolerance,
             qPrintable(QStringLiteral("block trimmed by %1 ticks (tolerance %2)")
                            .arg(firstTrim)
                            .arg(tolerance)));
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(firstClip->clipLen(), originalFirstLen);
    QCOMPARE(secondClip->clipLen(), originalSecondLen);

    // Arrow keys nudge the same block by one WYSIWYG grid step.
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
    TestSupport::trackMouseClick(&canvas, Qt::LeftButton, Qt::ControlModifier, fixture.point(2400, 1));
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    const auto originalFirstStart = firstClip->start() + firstClip->clipStart();
    const auto originalSecondStart = secondClip->start() + secondClip->clipStart();
    const auto step = canvas.snapStep(originalFirstStart);
    QVERIFY(step > 1);
    canvas.forceActiveFocus();
    const auto beforeNudge = fixture.runtime().documentVersion();
    QTest::keyClick(canvas.window(), Qt::Key_Right);
    QCOMPARE(fixture.runtime().documentVersion().revision, beforeNudge.revision + 1);
    QCOMPARE(firstClip->start() + firstClip->clipStart(), originalFirstStart + step);
    QCOMPARE(secondClip->start() + secondClip->clipStart(), originalSecondStart + step);
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(firstClip->start() + firstClip->clipStart(), originalFirstStart);
    QCOMPARE(secondClip->start() + secondClip->clipStart(), originalSecondStart);
    QVERIFY(!historyManager->canUndo());
}
