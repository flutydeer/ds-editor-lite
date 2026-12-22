#include "tst_application_gui.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "TestSupport/WaveFixture.h"
#include "TestSupport/MainWindowFixture.h"
#include "TestSupport/PointerInput.h"
#include "Global/TracksEditorGlobal.h"
#include "Global/AppGlobal.h"
#include "UI/Controls/PianoKeyboardItem.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/QuickEditorWindow.h"
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QCursor>
#include <QImage>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>

void ApplicationGuiTests::trackClipDragContinuesDuringEdgeScrollingAndStopsOnFinish_data() {
    QTest::addColumn<bool>("atProjectTail");
    QTest::newRow("inside-project") << false;
    QTest::newRow("past-project-tail") << true;
}

void ApplicationGuiTests::trackClipDragContinuesDuringEdgeScrollingAndStopsOnFinish() {
    QFETCH(bool, atProjectTail);
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TestSupport::TrackEditorWindow editor;
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    Automation::TrackDraftDto trackDraft;
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.start = atProjectTail ? appStatus->projectEditableLength.get() - 960 : 480;
    clipDraft.properties.length = 480;
    clipDraft.properties.clipLen = 480;
    trackDraft.clips.append(clipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    const auto *clip = *context->m_appModel->tracks().first()->clips().begin();
    const auto clipId = clip->id();
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    editor.resize(1000, 500);
    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive() && editor.isExposed());

    QVERIFY(canvas->setViewScale(atProjectTail ? 1.0 : 3.0, 1.0));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto originalTail = appStatus->projectEditableLength.get();
    const auto previousCursor = QCursor::pos();
    QPoint edge;
    bool pressed = false;
    const auto releaseInput = qScopeGuard([&] {
        if (pressed) {
            TestSupport::cancelTrackGesture(canvas);
            QTest::mouseRelease(&editor, Qt::LeftButton, Qt::NoModifier,
                                canvas->mapToScene(edge).toPoint());
        }
        QCursor::setPos(previousCursor);
    });
    for (const bool cancel : {true, false}) {
        TestSupport::setTrackStart(canvas, 0);
        if (atProjectTail)
            TestSupport::setTrackHorizontalOffset(canvas, canvas->scrollContentSize().width() - canvas->width());
        QCoreApplication::processEvents();
        auto item = TestSupport::trackClip(editor, clipId);
        QVERIFY(item);
        const auto press = TestSupport::trackScenePoint(canvas, item->sceneBounds().center());
        edge = QPoint(canvas->boundingRect().toRect().right() - 1, press.y());
        QVERIFY(canvas->boundingRect().toRect().contains(press));
        const auto windowPoint = [&](const QPoint &point) {
            return canvas->mapToScene(point).toPoint();
        };
        QCursor::setPos(canvas->mapToGlobal(press).toPoint());
        QTest::mouseMove(&editor, windowPoint(press));
        QTest::mousePress(&editor, Qt::LeftButton, Qt::NoModifier,
                          windowPoint(press));
        pressed = true;
        QVERIFY(editSessionManager->hasActiveTransaction());
        QCursor::setPos(canvas->mapToGlobal(edge).toPoint());
        QTest::mouseMove(&editor, windowPoint(edge));
        const auto firstPreview = item->start();
        const auto firstVisibleTick = canvas->startTick();
        // The timer must advance both the viewport and the preview without another move event.
        QTRY_VERIFY(canvas->startTick() > firstVisibleTick && item->start() > firstPreview);
        if (atProjectTail)
            QTRY_VERIFY(item->start() > originalTail);
        const auto lastPreview = item->start();
        QCOMPARE(item->clipLen(), clipDraft.properties.clipLen);
        QCOMPARE(clip->start(), clipDraft.properties.start);
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        if (cancel)
            QTest::keyClick(canvas->window(), Qt::Key_Escape);
        QTest::mouseRelease(&editor, Qt::LeftButton, Qt::NoModifier,
                            windowPoint(edge));
        pressed = false;
        QVERIFY(!editSessionManager->hasActiveTransaction());
        if (cancel)
            QCOMPARE(clip->start(), clipDraft.properties.start);
        else
            QVERIFY(clip->start() >= lastPreview);
        auto finishedItem = TestSupport::trackClip(editor, clipId);
        QVERIFY(finishedItem);
        QCOMPARE(finishedItem->start(), clip->start());
        QCOMPARE(finishedItem->clipLen(), clipDraft.properties.clipLen);
        QSignalSpy continuedScrolling(canvas, &TrackCanvasItem::timeRangeChanged);
        QVERIFY(!continuedScrolling.wait(100));
        QCOMPARE(runtime.documentVersion().revision, before.revision + (cancel ? 0 : 1));
    }
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(clip->start(), clipDraft.properties.start);
    QVERIFY(TestSupport::trackClip(editor, clipId));
    QCOMPARE(TestSupport::trackClip(editor, clipId)->start(), clipDraft.properties.start);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackCtrlDragStopsCopiesAtTheLastRealTrack() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));

    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    const auto clearDocument = qScopeGuard([&] {
        trackController->setPresentationWindow(nullptr);
        TestSupport::cancelTrackGesture(canvas);
        runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });

    Automation::TrackDraftDto upperTrack;
    upperTrack.name = QStringLiteral("Copy upper");
    Automation::ClipDraftDto upperDraft;
    upperDraft.type = Automation::ClipDraftDto::Type::Singing;
    upperDraft.properties.name = QStringLiteral("Copy upper clip");
    upperDraft.properties.start = 960;
    upperDraft.properties.length = 1920;
    upperDraft.properties.clipLen = 1920;
    upperTrack.clips.append(upperDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, upperTrack));
    Automation::TrackDraftDto lowerTrack;
    lowerTrack.name = QStringLiteral("Copy lower");
    Automation::ClipDraftDto lowerDraft = upperDraft;
    lowerDraft.properties.name = QStringLiteral("Copy lower clip");
    lowerTrack.clips.append(lowerDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 1, lowerTrack));

    auto *upperModel = appModel->tracks().at(0);
    auto *lowerModel = appModel->tracks().at(1);
    auto *upperClip = *upperModel->clips().begin();
    auto *lowerClip = *lowerModel->clips().begin();
    QVERIFY(upperClip && lowerClip);
    const auto upperId = upperClip->id();
    const auto lowerId = lowerClip->id();

    editor.resize(1200, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2.0, 0.575));
    TestSupport::setTrackStart(canvas, 0);
    canvas->setVerticalOffset(0);
    QCoreApplication::processEvents();
    auto upperItem = TestSupport::trackClip(editor, upperId);
    QVERIFY(upperItem);

    const auto rowHeight = TracksEditorGlobal::trackHeight * canvas->scaleY();
    const auto from = TestSupport::trackScenePoint(canvas, upperItem->sceneBounds().center());
    const auto to = TestSupport::trackScenePoint(canvas,
        upperItem->sceneBounds().center() + QPointF(0, rowHeight));
    const auto geometryDiagnostic = QStringLiteral("Viewport %1x%2, from (%3, %4), to (%5, %6)")
                                        .arg(canvas->width())
                                        .arg(canvas->height())
                                        .arg(from.x())
                                        .arg(from.y())
                                        .arg(to.x())
                                        .arg(to.y());
    QVERIFY2(canvas->boundingRect().toRect().contains(from), qPrintable(geometryDiagnostic));
    QVERIFY2(canvas->boundingRect().toRect().contains(to), qPrintable(geometryDiagnostic));

    historyManager->reset();
    const auto version = runtime.documentVersion();
    const auto before = TestSupport::projectSnapshot(*appModel);
    appStatus->selectedClips.set({upperId, lowerId});
    appStatus->activeClipId.set(upperId);

    // The block already ends on the last real track, so a copy has no row to move
    // down into: the pointer enters the virtual append row and the gesture stops.
    TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QMouseEvent move(QEvent::MouseMove, QPointF(to), QPointF(canvas->mapToGlobal(to)),
                     Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
    QApplication::sendEvent(canvas, &move);
    QCOMPARE(upperItem->trackIndex(), 0);
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), before);

    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::ControlModifier, to);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), before);
    QCOMPARE(upperModel->clips().count(), 1);
    QCOMPARE(lowerModel->clips().count(), 1);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackClipDragCommitsOrCancels_data() {
    QTest::addColumn<bool>("audio");
    QTest::addColumn<int>("edge");
    QTest::addColumn<bool>("cancel");
    QTest::addColumn<bool>("touch");
    QTest::newRow("singing-move") << false << 0 << false << false;
    QTest::newRow("singing-cancel-move") << false << 0 << true << false;
    QTest::newRow("singing-trim-left") << false << -1 << false << false;
    QTest::newRow("singing-extend-right") << false << 1 << false << false;
    QTest::newRow("audio-move") << true << 0 << false << false;
    QTest::newRow("audio-trim-left") << true << -1 << false << false;
    QTest::newRow("audio-extend-right") << true << 1 << false << false;
    QTest::newRow("audio-cancel-trim") << true << -1 << true << false;
    QTest::newRow("touch-move") << false << 0 << false << true;
    QTest::newRow("touch-cancel-move") << false << 0 << true << true;
}

void ApplicationGuiTests::trackClipDragCommitsOrCancels() {
    QFETCH(bool, audio);
    QFETCH(int, edge);
    QFETCH(bool, cancel);
    QFETCH(bool, touch);
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto clearDocument = qScopeGuard([&] {
        trackController->setPresentationWindow(nullptr);
        runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
        const auto finished = QTest::qWaitFor([] { return taskManager->tasks().isEmpty(); }, 10000);
        QTest::qVerify(finished, "audio tasks finished", "release the clip gesture fixture",
                       __FILE__, __LINE__);
        if (QTest::currentTestFailed())
            directory.setAutoRemove(false);
    });
    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    const auto discardUnfinishedDrag = qScopeGuard([canvas, touch] {
        if (touch) {
            QEvent deactivate(QEvent::WindowDeactivate);
            QApplication::sendEvent(canvas, &deactivate);
        }
        TestSupport::cancelTrackGesture(canvas);
    });

    constexpr int originalStart = 480;
    constexpr int clipLength = 1920;
    constexpr int moveTicks = 480;
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.name = QStringLiteral("Dragged clip");
    clipDraft.properties.start = originalStart;
    clipDraft.properties.length = clipLength;
    clipDraft.properties.clipLen = clipLength;
    if (audio) {
        clipDraft.type = Automation::ClipDraftDto::Type::Audio;
        clipDraft.audioPath = directory.filePath(QStringLiteral("gesture.wav"));
        QVERIFY(TestSupport::writeWave(clipDraft.audioPath, QVector<float>(40000, 0.1f), 1, 8000));
        clipDraft.hasRealTimeAnchor = true;
        clipDraft.properties.start = 0;
        clipDraft.properties.clipStart = originalStart;
        clipDraft.properties.length = 4800;
        clipDraft.properties.trimStartMs = 500;
        clipDraft.properties.playLengthMs = 2000;
        clipDraft.properties.materialLengthMs = 5000;
    }
    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Track gesture");
    trackDraft.clips.append(clipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    auto *track = context->m_appModel->tracks().first();
    QCOMPARE(track->clips().count(), 1);
    const auto *clip = *track->clips().begin();
    QVERIFY(clip);
    if (audio) {
        const auto *audioClip = qobject_cast<const AudioClip *>(clip);
        QVERIFY(audioClip && audioClip->hasRealTimeAnchor());
        QTRY_VERIFY(audioClip->audioInfo().frames > 0);
        QTRY_VERIFY(taskManager->tasks().isEmpty());
    }
    const auto clipId = clip->id();
    auto item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);

    editor.resize(1200, 500);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();

    auto *touchDevice = touch ? QTest::createTouchDevice() : nullptr;
    TestSupport::TrackTouchSequence touchSequence(*canvas, touchDevice);
    const auto before = runtime.documentVersion();
    if (touch) {
        const auto beforePan = TestSupport::projectSnapshot(*context->m_appModel);
        const auto from = canvas->boundingRect().toRect().center() + QPoint(0, 100);
        const auto to = from + QPoint(-60, 0);
        const auto left = qRound(canvas->scrollOffset().x());
        touchSequence.press(0, from).commit();
        touchSequence.move(0, from + QPoint(-25, 0)).commit();
        QTest::qWait(20);
        touchSequence.move(0, to).commit();
        QTRY_VERIFY(qRound(canvas->scrollOffset().x()) > left);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforePan);
        QVERIFY(!historyManager->canUndo());
        touchSequence.release(0, to).commit();
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(canvas, &deactivate);
        QVERIFY(!EditorPointer::isTouchStreamActive());
        TestSupport::setTrackStart(canvas, 0);
    }
    const auto originalRect = item->sceneBounds();
    const auto clipState = [clip] {
        const auto properties = Automation::clipPropertiesDto(*clip);
        return std::tuple{properties.start,           properties.length,
                          properties.clipStart,       properties.clipLen,
                          properties.trimStartMs,     properties.playLengthMs,
                          properties.materialLengthMs};
    };
    const auto originalProperties = clipState();
    const auto originalModelStart = clip->start();
    auto pressPoint = originalRect.center();
    if (edge < 0)
        pressPoint.setX(originalRect.left() + 2);
    else if (edge > 0)
        pressPoint.setX(originalRect.right() - 2);
    const auto press = TestSupport::trackScenePoint(canvas, pressPoint);
    const auto deltaPixels = TestSupport::trackSceneX(canvas, moveTicks) - TestSupport::trackSceneX(canvas, 0);
    const auto release = TestSupport::trackScenePoint(canvas, pressPoint + QPointF(deltaPixels, 0));
    const int expectedLeft = originalStart + (edge <= 0 ? moveTicks : 0);
    const int expectedLength = clipLength + edge * moveTicks;
    QVERIFY(canvas->boundingRect().toRect().contains(press));
    QVERIFY(canvas->boundingRect().toRect().contains(release));
    QCOMPARE(canvas->clipIdAt(press), item->id);
    QVERIFY(!item->isSelected());

    if (touch) {
        touchSequence.press(0, press).commit();
        touchSequence.release(0, press).commit();
        QTRY_VERIFY(item->isSelected());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(clipState(), originalProperties);
        QVERIFY(!historyManager->canUndo());
    }
    if (touch)
        touchSequence.press(0, press).commit();
    else
        TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(runtime.documentVersion(), before);

    if (touch) {
        touchSequence.move(0, release).commit();
    } else {
        QMouseEvent move(QEvent::MouseMove, QPointF(release),
                         QPointF(canvas->mapToGlobal(release)), Qt::NoButton,
                         Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
    }
    QVERIFY(item->isSelected());
    // Audio clips become the active clip too: the bottom panel hosts a read-only
    // audio view and its name editor for them
    QCOMPARE(item->activeClip(), true);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{clipId});
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{clipId});
    QCOMPARE(appStatus->activeClipId.get(), clipId);
    QTRY_COMPARE(item->start() + item->clipStart(), expectedLeft);
    QCOMPARE(item->clipLen(), expectedLength);
    QCOMPARE(clipState(), originalProperties);
    QCOMPARE(item->sceneBounds().left(), originalRect.left() + (edge <= 0 ? deltaPixels : 0));
    QCOMPARE(item->sceneBounds().width(), originalRect.width() + edge * deltaPixels);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editSessionManager->hasActiveTransaction());

    if (touch) {
        if (cancel) {
            QEvent deactivate(QEvent::WindowDeactivate);
            QApplication::sendEvent(canvas, &deactivate);
        }
        touchSequence.release(0, release).commit();
        QVERIFY(!EditorPointer::isTouchStreamActive());
    } else {
        if (cancel)
            QTest::keyClick(canvas->window(), Qt::Key_Escape);
        TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, release);
    }
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
    item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);
    QCOMPARE(clip->start() + clip->clipStart(), cancel ? originalStart : expectedLeft);
    QCOMPARE(item->start(), clip->start());
    QCOMPARE(clip->clipLen(), cancel ? clipLength : expectedLength);
    QCOMPARE(item->clipLen(), clip->clipLen());
    QCOMPARE(item->length(), clip->length());
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{clipId});
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{clipId});

    if (cancel) {
        QCOMPARE(clipState(), originalProperties);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(item->sceneBounds(), originalRect);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(!historyManager->canRedo());
        return;
    }

    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    const auto committedProperties = clipState();
    if (audio) {
        const auto *audioClip = qobject_cast<const AudioClip *>(clip);
        QCOMPARE(audioClip->trimStartMs(), edge < 0 ? 1000.0 : 500.0);
        QCOMPARE(audioClip->playLengthMs(), 2000.0 + edge * 500.0);
        QCOMPARE(audioClip->materialLengthMs(), 5000.0);
    }
    QVERIFY(historyManager->canUndo());
    QVERIFY(!historyManager->canRedo());
    const auto undone = runtime.history().undo(commandContext());
    QVERIFY(undone && undone.get().changed);
    QCOMPARE(clipState(), originalProperties);
    item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);
    QCOMPARE(item->start(), originalModelStart);
    QCOMPARE(item->sceneBounds(), originalRect);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(clipState(), committedProperties);
    item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);
    QCOMPARE(item->start() + item->clipStart(), expectedLeft);
    QCOMPARE(item->clipLen(), expectedLength);
}

void ApplicationGuiTests::trackTouchClipHandlesResizeNarrowClipsFromTheRightBand() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Handle track");
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.name = QStringLiteral("Narrow clip");
    clipDraft.properties.start = 480;
    clipDraft.properties.length = 120;
    clipDraft.properties.clipLen = 120;
    trackDraft.clips = {clipDraft};
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    auto *clip = *context->m_appModel->tracks().first()->clips().begin();
    QVERIFY(clip);
    const auto clipId = clip->id();
    const auto originalStart = clip->start() + clip->clipStart();
    const auto originalLength = clip->clipLen();

    editor.resize(1200, 500);
    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    canvas->setVerticalOffset(0);
    QCoreApplication::processEvents();
    auto item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);
    historyManager->reset();

    const auto bounds = item->sceneBounds();
    QVERIFY(bounds.width() < EditorPointer::touchToleranceScale * AppGlobal::resizeTolerance);
    const auto select =
        TestSupport::trackScenePoint(canvas, QPointF(bounds.center().x(), bounds.center().y()));
    const auto press =
        TestSupport::trackScenePoint(canvas, QPointF(bounds.right() + 8, bounds.center().y()));
    const auto release = press + QPoint(24, 0);
    QVERIFY(canvas->boundingRect().toRect().contains(select));
    QVERIFY(canvas->boundingRect().toRect().contains(press));
    QVERIFY(canvas->boundingRect().toRect().contains(release));

    auto *device = QTest::createTouchDevice();
    TestSupport::TrackTouchSequence touch(*canvas, device);
    bool pressed = false;
    const auto releaseTouch = qScopeGuard([&] {
        if (!pressed)
            return;
        QTouchEvent cancel(QEvent::TouchCancel, device);
        QApplication::sendEvent(canvas, &cancel);
        touch.release(0, release).commit();
    });
    touch.press(0, select).commit();
    pressed = true;
    touch.release(0, select).commit();
    pressed = false;
    QTRY_VERIFY(item->isSelected());
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{clipId});
    QVERIFY(!historyManager->canUndo());

    const auto before = runtime.documentVersion();
    touch.press(0, press).commit();
    pressed = true;
    touch.move(0, release).commit();
    QTRY_VERIFY(editSessionManager->hasActiveTransaction());
    touch.release(0, release).commit();
    pressed = false;
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(clip->start() + clip->clipStart(), originalStart);
    QVERIFY2(clip->clipLen() > originalLength,
             qPrintable(QStringLiteral("clip stayed at %1 ticks").arg(clip->clipLen())));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(historyManager->canUndo());
}

void ApplicationGuiTests::activeClipMoveRebindsThePianoTrackColor_data() {
    QTest::addColumn<QSize>("maximumWindowSize");
    QTest::newRow("default-window") << QSize(1200, 900);
    QTest::newRow("small-desktop") << QSize(944, 565);
}

void ApplicationGuiTests::activeClipMoveRebindsThePianoTrackColor() {
    QFETCH(QSize, maximumWindowSize);
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TestSupport::MainWindowFixture host;
    host.window->setMaximumSize(maximumWindowSize);
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.start = 480;
    clipDraft.properties.length = 1920;
    clipDraft.properties.clipLen = 1920;
    Automation::TrackDraftDto sourceDraft;
    sourceDraft.name = QStringLiteral("Source track");
    sourceDraft.resolveColorIndex = false;
    sourceDraft.colorIndex = 1;
    sourceDraft.clips.append(clipDraft);
    Automation::TrackDraftDto targetDraft;
    targetDraft.name = QStringLiteral("Target track");
    targetDraft.resolveColorIndex = false;
    targetDraft.colorIndex = 2;
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, sourceDraft));
    QVERIFY(runtime.project().insertTrack(commandContext(), 1, targetDraft));
    auto *source = context->m_appModel->tracks().at(0);
    auto *target = context->m_appModel->tracks().at(1);
    auto *clip = *source->clips().begin();
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto *editor = host.window->tracks();
    auto *canvas = host.window->tracks()->canvas();
    auto *keys = host.window->findChild<PianoKeyboardItem *>();
    QVERIFY(editor && canvas && keys);
    auto *trackItem = canvas;
    auto *trackInput = canvas->window();
    QVERIFY(trackItem && trackInput && trackItem->isVisible());

    // Use compact track rows when the native desktop constrains the window.
    QVERIFY(canvas->setViewScale(2.0, 0.575));
    TestSupport::setTrackStart(canvas, 0);
    canvas->setVerticalOffset(0);
    QCoreApplication::processEvents();
    auto item = TestSupport::trackClip(*editor, clip->id());
    QVERIFY(item);
    const auto rowHeight = TracksEditorGlobal::trackHeight * canvas->scaleY();
    // The target row can be partially visible, so its center need not be a valid drop point.
    const auto pressArea =
        item->sceneBounds().intersected(canvas->logicalVisibleRect().adjusted(0, 0, 0, -rowHeight));
    QVERIFY(!pressArea.isEmpty());
    const auto localPress = TestSupport::trackScenePoint(canvas, pressArea.center());
    const auto localRelease =
        TestSupport::trackScenePoint(canvas, pressArea.center() + QPointF(0, rowHeight));
    const auto press = trackItem->mapToScene(localPress).toPoint();
    const auto release = trackItem->mapToScene(localRelease).toPoint();
    const auto geometryDiagnostic =
        QStringLiteral("Viewport %1x%2, press (%3, %4), release (%5, %6), scaleY %7")
            .arg(trackItem->width())
            .arg(trackItem->height())
            .arg(localPress.x())
            .arg(localPress.y())
            .arg(localRelease.x())
            .arg(localRelease.y())
            .arg(canvas->scaleY());
    QVERIFY2(trackItem->boundingRect().contains(localPress), qPrintable(geometryDiagnostic));
    QVERIFY2(trackItem->boundingRect().contains(localRelease), qPrintable(geometryDiagnostic));
    QTest::mouseClick(trackInput, Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(appStatus->activeClipId.get(), clip->id());
    QTRY_VERIFY(keys->isVisible() && !keys->size().isEmpty());
    auto *keyboardInput = keys->window();
    QVERIFY(keyboardInput && keyboardInput->isVisible());
    const auto savedCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(savedCursor); });
    // Sample the filled portion of the hovered white key, away from labels and black keys.
    const QPointF keySample(keys->width() * 0.7, std::floor(keys->height() * 0.5) + 3.5);
    const auto hoverKey = [&] {
        const QPoint point = keys->mapToScene(keySample).toPoint();
        TestSupport::hoverWindowAtGlobal(*keyboardInput,
                                         keyboardInput->mapToGlobal(point - QPoint(0, 4)));
        TestSupport::hoverWindowAtGlobal(*keyboardInput, keyboardInput->mapToGlobal(point));
    };
    const auto keyboardHighlight = [&] {
        const auto frame = keyboardInput->grabWindow();
        const auto pixel =
            (keys->mapToScene(keySample) * keyboardInput->effectiveDevicePixelRatio()).toPoint();
        return frame.rect().contains(pixel) ? frame.pixelColor(pixel) : QColor{};
    };
    hoverKey();
    const auto originalColor = keyboardHighlight();
    QVERIFY(originalColor.isValid());
    historyManager->reset();
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const auto version = runtime.documentVersion();
    QTest::mousePress(trackInput, Qt::LeftButton, Qt::NoModifier, press);
    const auto cancelOnFailure = qScopeGuard([&] {
        if (editSessionManager->hasActiveTransaction()) {
            TestSupport::cancelTrackGesture(canvas);
            QTest::mouseRelease(trackInput, Qt::LeftButton, Qt::NoModifier, release);
        }
    });
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(trackInput->mapToGlobal(release)), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(trackInput, &move);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QTest::mouseRelease(trackInput, Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(source->clips().count(), 0);
    QCOMPARE(target->clips().count(), 1);
    QCOMPARE(*target->clips().begin(), clip);
    QCOMPARE(runtime.documentVersion().revision, version.revision + 1);
    hoverKey();
    QColor movedColor;
    QTRY_VERIFY((movedColor = keyboardHighlight()).isValid() && movedColor != originalColor);
    QVERIFY(
        runtime.project().setTrackColor(commandContext(), Automation::TrackId(source->id()), 3));
    QCOMPARE(keyboardHighlight(), movedColor);
    QVERIFY(
        runtime.project().setTrackColor(commandContext(), Automation::TrackId(target->id()), 4));
    const auto changedColor = keyboardHighlight();
    QVERIFY(changedColor.isValid() && changedColor != movedColor);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(keyboardHighlight(), movedColor);
    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QCOMPARE(keyboardHighlight(), originalColor);
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(target->clips().count(), 1);
    QCOMPARE(*target->clips().begin(), clip);
    QVERIFY(runtime.history().redo(commandContext()));
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(keyboardHighlight(), changedColor);
}

void ApplicationGuiTests::trackClipDropOnAppendRowCreatesTrack() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Source");
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.name = QStringLiteral("Phrase");
    clipDraft.properties.start = 480;
    clipDraft.properties.length = 1920;
    clipDraft.properties.clipLen = 1920;
    Automation::NoteDraftDto noteDraft;
    noteDraft.localStart = 120;
    noteDraft.length = 480;
    noteDraft.keyIndex = 60;
    noteDraft.lyric = QStringLiteral("la");
    noteDraft.language = QStringLiteral("eng");
    clipDraft.notes = {noteDraft};
    trackDraft.clips = {clipDraft};

    // The view has to exist first: it builds its rows and clip items from the
    // model signals, not from a snapshot taken in the constructor.
    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    editor.resize(1200, 500);

    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    const auto *source = context->m_appModel->tracks().first();
    const auto clipId = (*source->clips().begin())->id();
    QVERIFY(canvas->setViewScale(2.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    canvas->setVerticalOffset(0);
    QCoreApplication::processEvents();

    auto item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);
    const auto clipCenter = item->sceneBounds().center();
    const auto press = TestSupport::trackScenePoint(canvas, clipCenter);
    // One row below the only real track: the virtual append row.
    const auto release = TestSupport::trackScenePoint(
        canvas, QPointF(clipCenter.x(), TracksEditorGlobal::trackHeight * 1.5));
    QVERIFY(canvas->boundingRect().toRect().contains(press));
    QVERIFY(canvas->boundingRect().toRect().contains(release));

    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto modelBefore = TestSupport::projectSnapshot(*context->m_appModel);
    TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::NoModifier, press);
    const auto cancelOnFailure = qScopeGuard([&] {
        if (editSessionManager->hasActiveTransaction()) {
            TestSupport::cancelTrackGesture(canvas);
            TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, release);
        }
    });
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(canvas->mapToGlobal(release)), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &move);
    QVERIFY(editSessionManager->hasActiveTransaction());
    // The track only exists after the release: the drag itself writes nothing.
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), modelBefore);
    QSignalSpy submitted(canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(canvas, &EditorCanvasItem::backendFailed);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(!editSessionManager->hasActiveTransaction());

    QCOMPARE(context->m_appModel->tracks().size(), 2);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    const auto *created = context->m_appModel->tracks().last();
    QVERIFY(created != source);
    QCOMPARE(created->name(), TrackController::tr("New Track"));
    QCOMPARE(created->clips().count(), 1);
    QCOMPARE((*created->clips().begin())->id(), clipId);
    QCOMPARE(source->clips().count(), 0);
    QCOMPARE(source->name(), QStringLiteral("Source"));
    QTRY_VERIFY(!submitted.isEmpty() || !failed.isEmpty());
    QVERIFY(failed.isEmpty());
    QCOMPARE(item->trackIndex(), 1);

    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    QCOMPARE(source->clips().count(), 1);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), modelBefore);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(context->m_appModel->tracks().size(), 2);
    QCOMPARE((*context->m_appModel->tracks().last()->clips().begin())->id(), clipId);
}

void ApplicationGuiTests::trackAppendRowDoubleClickCreatesTrack() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    editor.resize(1200, 500);

    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Lead");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    QVERIFY(canvas->setViewScale(1.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    canvas->setVerticalOffset(0);
    QCoreApplication::processEvents();

    const auto appendRowPoint = TestSupport::trackScenePoint(canvas,
        QPointF(TestSupport::trackSceneX(canvas, 960), TracksEditorGlobal::trackHeight * 1.5));
    QVERIFY(canvas->boundingRect().toRect().contains(appendRowPoint));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, appendRowPoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, appendRowPoint);
    QCOMPARE(context->m_appModel->tracks().size(), 2);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QCOMPARE(context->m_appModel->tracks().last()->name(), TrackController::tr("New Track"));
    // A double click on a real track keeps creating a singing clip there.
    const auto trackRowPoint = TestSupport::trackScenePoint(canvas,
        QPointF(TestSupport::trackSceneX(canvas, 960), TracksEditorGlobal::trackHeight * 0.5));
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, trackRowPoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, trackRowPoint);
    QCOMPARE(context->m_appModel->tracks().size(), 2);
    QCOMPARE(context->m_appModel->tracks().first()->clips().count(), 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackHitTestingFollowsEditsBeforeTheNextFrame() {
    auto &runtime = *context->m_coreRuntime;
    Automation::TrackDraftDto draft;
    Automation::ClipDraftDto clip;
    clip.properties.start = 480;
    clip.properties.length = 480;
    clip.properties.clipLen = 480;
    draft.clips.append(clip);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    const auto *track = context->m_appModel->tracks().first();
    const auto id = (*track->clips().begin())->id();

    TrackCanvasItem canvas;
    canvas.setSize({960, 240});
    canvas.setSceneLength(9600);
    QVERIFY(canvas.setViewScale(1, 1));
    TestSupport::setTrackStart(&canvas, 0);
    const auto point = [&](int tick) {
        return QPointF(TestSupport::trackSceneX(&canvas, tick) - canvas.scrollOffset().x(),
                       TracksEditorGlobal::trackHeight * canvas.scaleY() / 2);
    };
    const auto before = point(720);
    const auto after = point(2160);
    QVERIFY(canvas.boundingRect().contains(before) && canvas.boundingRect().contains(after));
    QCOMPARE(canvas.clipIdAt(before), id);
    QCOMPARE(canvas.clipIdAt(after), -1);

    // Input can arrive synchronously between a model notification and the next polish.
    QVERIFY(runtime.project().moveClips(
        commandContext(), {{Automation::ClipId(id), Automation::TrackId(track->id()), 1920}}));
    QCOMPARE(canvas.clipIdAt(before), -1);
    QCOMPARE(canvas.clipIdAt(after), id);
    const auto moved = canvas.clipPresentation(id);
    QVERIFY(moved && moved->viewportRect.contains(after));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(canvas.clipIdAt(before), id);
    QCOMPARE(canvas.clipIdAt(after), -1);
}
