#include "tst_native_desktop.h"
#include "TrackEditorFixture.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickTrackCanvas.h"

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
#include "UI/Views/Common/TimelineItem.h"
#include "UI/Views/Common/EditorTouchGesture.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/MainWindow.h"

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
#include <QCursor>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QJsonArray>
#include <QMimeData>
#include <QPointer>
#include <QScopeGuard>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTouchEvent>
#include <QWindow>
#include <QWheelEvent>
#include <QtTest/QTest>

#include <cmath>

using NativeTracks::TrackFixture;
using NativeTracks::reevaluateHover;

void NativeDesktopTests::trackNavigationKeepsTheCanvasAndTrackListAligned() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    GuiDocumentFixture application;
    QVERIFY2(application.attachToApplication(), qPrintable(application.error));
    auto &runtime = *application.context->m_coreRuntime;
    MainWindow window;
    const auto reset = qScopeGuard([] {
        clipController->setClip(nullptr);
        trackController->setPresentationWindow(nullptr);
        Toast::setPresentationWindow(nullptr);
    });
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    for (int index = 0; index < 8; ++index) {
        Automation::TrackDraftDto track;
        track.name = QStringLiteral("Track %1").arg(index + 1);
        document.tracks.append(track);
    }
    QVERIFY(runtime.documents().commitNewDocument({.expected = runtime.documentVersion()}, document));
    historyManager->reset();
    auto *canvas = window.tracks()->canvas();
    auto *timeline = window.findChild<TimelineItem *>(QStringLiteral("tracksTimelineView"));
    auto *tracks = window.tracks()->trackList();
    auto *workspace = &window;
    QVERIFY(canvas && timeline && tracks && workspace);
    auto *item = canvas;
    TestSupport::placeWindowOnScreen(window, {1200, 500});
    window.show();
    window.requestActivate();
    QVERIFY(window.setEditorPanelVisibility(true, false));
    QTRY_VERIFY(window.isActive());
    QCOMPARE(canvas->window(), workspace);
    QVERIFY(canvas->setViewScale(2.0, 2.0));
    QVERIFY(canvas->centerAt(1920, 3));
    QSignalSpy frames(canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(canvas, &EditorCanvasItem::backendFailed);
    canvas->requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*application.context->m_appModel);
    const auto wheel = [workspace](QQuickItem &target, int delta,
                                  Qt::KeyboardModifiers modifiers = {}) {
        const auto point = TestSupport::quickCenter(&target);
        QWheelEvent event(point, workspace->mapToGlobal(point), {}, {0, delta}, Qt::NoButton,
                          modifiers, Qt::NoScrollPhase, false);
        event.setAccepted(false);
        QApplication::sendEvent(workspace, &event);
        return event.isAccepted();
    };

    const auto horizontalScale = canvas->scaleX();
    QVERIFY(wheel(*timeline, 120));
    QTRY_VERIFY(canvas->scaleX() > horizontalScale);
    const auto horizontalStart = canvas->startTick();
    QVERIFY(wheel(*canvas, -120, Qt::ShiftModifier));
    QTRY_VERIFY(canvas->startTick() > horizontalStart);

    const auto verticalScale = canvas->scaleY();
    const auto rowHeight = tracks->rowRect(3).height();
    QVERIFY(wheel(*tracks->rootObject(), 120, Qt::AltModifier));
    QTRY_VERIFY(canvas->scaleY() > verticalScale);
    QTRY_VERIFY(tracks->rowRect(3).height() > rowHeight);
    const auto offset = canvas->logicalVisibleRect().top();
    QVERIFY(wheel(*tracks->rootObject(), -120));
    QTRY_VERIFY(canvas->logicalVisibleRect().top() > offset);
    QTRY_COMPARE(qRound(tracks->scrollOffset()), qRound(canvas->logicalVisibleRect().top()));
    const auto scrolled = canvas->logicalVisibleRect().top();
    QVERIFY(wheel(*canvas, 120));
    QTRY_VERIFY(canvas->logicalVisibleRect().top() < scrolled);
    QTRY_COMPARE(qRound(tracks->scrollOffset()), qRound(canvas->logicalVisibleRect().top()));

    const auto localCenter = item->boundingRect().center();
    const auto center = item->mapToScene(localCenter).toPoint();
    const auto gestureCenter = item->mapFromScene(center);
    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(workspace, device, false);
    bool fingersDown = false;
    const auto releaseFingers = qScopeGuard([&] {
        if (fingersDown) {
            QTouchEvent cancel(QEvent::TouchCancel, device);
            QApplication::sendEvent(workspace, &cancel);
            touch.release(0, center - QPoint(75, 45)).release(1, center + QPoint(75, 45)).commit();
        }
    });
    touch.press(0, center - QPoint(50, 30)).press(1, center + QPoint(50, 30)).commit();
    fingersDown = true;
    // Touch takes ownership from the preceding wheel animation before anchoring the pinch.
    const auto oldScaleX = canvas->scaleX();
    const auto oldScaleY = canvas->scaleY();
    const auto tickAtCenter = canvas->startTick() + gestureCenter.x() *
                                                        (canvas->endTick() - canvas->startTick()) /
                                                        item->width();
    const auto sceneYAtCenter = (canvas->logicalVisibleRect().top() + gestureCenter.y()) / oldScaleY;
    touch.move(0, center - QPoint(75, 45)).move(1, center + QPoint(75, 45)).commit();
    QTRY_VERIFY(canvas->scaleX() > oldScaleX && canvas->scaleY() > oldScaleY);
    const auto zoomedTick = canvas->startTick() + gestureCenter.x() *
                                                      (canvas->endTick() - canvas->startTick()) /
                                                      item->width();
    const auto zoomedY = (canvas->logicalVisibleRect().top() + gestureCenter.y()) / canvas->scaleY();
    const auto horizontalPixelError = qAbs(zoomedTick - tickAtCenter) * item->width() /
                                      (canvas->endTick() - canvas->startTick());
    const auto verticalPixelError = qAbs(zoomedY - sceneYAtCenter) * canvas->scaleY();
    const auto pixelTolerance = 1.0 / workspace->devicePixelRatio();
    // Compare the visible anchor at physical-pixel precision, independent of timeline zoom.
    QVERIFY2(horizontalPixelError <= pixelTolerance,
             qPrintable(QStringLiteral("Tick anchor %1 -> %2; horizontal scale %3 -> %4")
                            .arg(tickAtCenter)
                            .arg(zoomedTick)
                            .arg(oldScaleX)
                            .arg(canvas->scaleX())));
    QVERIFY2(verticalPixelError <= pixelTolerance,
             qPrintable(QStringLiteral("Vertical anchor %1 -> %2; vertical scale %3 -> %4")
                            .arg(sceneYAtCenter)
                            .arg(zoomedY)
                            .arg(oldScaleY)
                            .arg(canvas->scaleY())));
    QTRY_COMPARE(qRound(tracks->scrollOffset()), qRound(canvas->logicalVisibleRect().top()));
    touch.release(0, center - QPoint(75, 45)).release(1, center + QPoint(75, 45)).commit();
    fingersDown = false;

    workspace->requestActivate();
    tracks->rootObject()->forceActiveFocus();
    QTest::keyClick(workspace, Qt::Key_Home);
    QTRY_COMPARE(tracks->currentRow(), 0);
    for (int index = 1; index < tracks->trackCount(); ++index)
        QTest::keyClick(workspace, Qt::Key_Down);
    QTRY_COMPARE(tracks->currentRow(), tracks->trackCount() - 1);
    QTRY_COMPARE(qRound(canvas->logicalVisibleRect().top()), qRound(tracks->scrollOffset()));

    canvas->setVerticalOffset(0);
    const auto start = canvas->mapToScene({canvas->width() / 2, canvas->height() / 4}).toPoint();
    const auto end = start + QPoint(0, 80);
    touch.press(2, start).commit();
    {
        const auto release = qScopeGuard([&] { touch.release(2, end).commit(); });
        QVERIFY(TestSupport::moveTouchAcrossFrames(*workspace, touch, 2, start, end));
        QTRY_VERIFY(canvas->scrollOffset().y() < 0);
        QCOMPARE(canvas->logicalVisibleRect().top(), 0.);
        QCOMPARE(tracks->scrollOffset(), canvas->scrollOffset().y());
        auto *first = TestSupport::findQuickItem(tracks->rootObject(), [](QQuickItem *item) {
            return item->objectName() == "trackControlRow" && item->property("index").toInt() == 0;
        });
        QVERIFY(first);
        const auto top = first->mapToItem(tracks->rootObject(), QPointF()).y();
        QVERIFY(std::abs(top + canvas->scrollOffset().y()) <= 1.);
    }
    QTRY_COMPARE(canvas->scrollOffset().y(), 0.);
    QCOMPARE(tracks->scrollOffset(), 0.);

    // A drag that starts in the sidebar uses the list's native resistance.
    auto *sidebar = tracks->rootObject();
    const auto listStart = sidebar->mapToScene({sidebar->width() / 2, 82}).toPoint();
    const auto listEnd = listStart + QPoint(0, 80);
    touch.press(3, listStart).commit();
    {
        const auto release = qScopeGuard([&] { touch.release(3, listEnd).commit(); });
        QVERIFY(TestSupport::moveTouchAcrossFrames(*workspace, touch, 3, listStart, listEnd));
        QTRY_VERIFY(tracks->scrollOffset() < 0);
        QCOMPARE(canvas->scrollOffset().y(), tracks->scrollOffset());
        QCOMPARE(canvas->logicalVisibleRect().top(), 0.);
    }
    QTRY_COMPARE(tracks->scrollOffset(), 0.);
    QCOMPARE(canvas->scrollOffset().y(), 0.);
    const auto previousFrame = frames.size();
    canvas->requestFrame();
    QTRY_VERIFY(frames.size() > previousFrame);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*application.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::trackRubberBandScrollsPastPartiallyVisibleClips() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("Track selection requires a native window backend");
    GuiDocumentFixture application;
    QVERIFY2(application.attachToApplication(), qPrintable(application.error));
    const auto originalCursor = QCursor::pos();
    const auto restore = qScopeGuard([&] {
        trackController->setPresentationWindow(nullptr);
        QCursor::setPos(originalCursor);
    });
    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    auto *list = editor.editor().trackList();
    QVERIFY(list && canvas);

    Automation::ClipDraftDto clip;
    clip.properties.length = clip.properties.clipLen = 7680;
    Automation::TrackDraftDto track;
    track.clips.append(clip);
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = QList<Automation::TrackDraftDto>(12, track);
    auto &runtime = *application.context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        {.expected = runtime.documentVersion(), .source = Automation::InvocationSource::Test},
        document));
    TestSupport::placeWindowOnScreen(editor, {1000, 480});
    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive());
    trackController->setSelectedTrackIndex(0);
    QVERIFY(editor.editor().setViewScale(2.0, 2.0));
    QVERIFY(editor.editor().centerAt(clip.properties.clipLen, 6));
    // Leave half a row visible. Extending the rectangle into it must not reveal the whole row.
    constexpr int firstVisibleRow = 5;
    const auto rowHeight = qRound(list->rowRect(firstVisibleRow).height());
    const int initialOffset = firstVisibleRow * rowHeight + rowHeight / 2;
    list->setScrollOffset(initialOffset);
    QCOMPARE(qRound(list->scrollOffset()), initialOffset);
    const auto clipEnd = qRound(canvas->width() / 2);
    const QPoint start(clipEnd + 35, qRound(canvas->height()) - 28);
    const auto pressRow = list->rowAt({1., double(start.y())});
    const auto press = canvas->mapToScene(start).toPoint();
    const auto inside = canvas->mapToScene(QPoint(clipEnd - 35, rowHeight / 2 - 5)).toPoint();
    const auto edge = canvas->mapToScene(QPoint(clipEnd - 35, 24)).toPoint();
    QSignalSpy trackChanges(appStatus, &AppStatus::selectedTrackIndexChanged);
    QTest::mousePress(&editor, Qt::LeftButton, Qt::NoModifier, press);
    const auto release = qScopeGuard([&] {
        if (QGuiApplication::mouseButtons().testFlag(Qt::LeftButton))
            QTest::mouseRelease(&editor, Qt::LeftButton, Qt::NoModifier, edge);
    });
    QTest::mouseMove(&editor, inside);
    QCOMPARE(qRound(list->scrollOffset()), initialOffset);
    QCursor::setPos(editor.mapToGlobal(edge));
    QTest::mouseMove(&editor, edge);
    reevaluateHover(*canvas);
    QTRY_COMPARE_WITH_TIMEOUT(qRound(list->scrollOffset()), 0, 7000);
    QVERIFY(trackChanges.isEmpty());
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    QTest::mouseRelease(&editor, Qt::LeftButton, Qt::NoModifier, edge);
    const auto &tracks = appModel->tracks();
    const auto selected = appStatus->selectedClips.get();
    QVERIFY(selected.contains((*tracks.at(firstVisibleRow)->clips().begin())->id()));
    QVERIFY(selected.contains((*tracks.constFirst()->clips().begin())->id()));
    QCOMPARE(list->currentRow(), pressRow);
}

void NativeDesktopTests::clipDragScrollsAtTheEdgeAndStopsOnCancel_data() {
    QTest::addColumn<bool>("atProjectTail");
    QTest::newRow("inside-project") << false;
    QTest::newRow("past-project-tail") << true;
}

void NativeDesktopTests::clipDragScrollsAtTheEdgeAndStopsOnCancel() {
    QFETCH(bool, atProjectTail);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    const auto projectTail = appStatus->projectEditableLength.get();
    if (atProjectTail) {
        const auto start = projectTail - 3840 - fixture.clip()->length();
        QVERIFY(fixture.runtime().project().moveClips(
            fixture.command(), {
                                   {Automation::ClipId(fixture.clipId),
                                    Automation::TrackId(fixture.firstTrackId), start}
        }));
        QVERIFY(canvas.setViewScale(1.0, 1.0));
        QVERIFY(canvas.centerAt(projectTail, 0.5));
        historyManager->reset();
    }
    QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(canvas.window()->isActive());
    const auto oldCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(oldCursor); });
    const auto before = fixture.runtime().documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    const auto press = fixture.point(fixture.clip()->start() + 480, 0);
    const auto edge = QPoint(qRound(canvas.width()) - 2, press.y());
    QVERIFY(canvas.boundingRect().contains(press));
    const auto release = qScopeGuard(
        [&] { TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, edge); });
    TestSupport::trackMousePress(&canvas, Qt::LeftButton, Qt::NoModifier, press);
    QCursor::setPos(canvas.mapToGlobal(edge).toPoint());
    TestSupport::trackMouseMove(&canvas, edge);
    QVERIFY(editSessionManager->hasActiveTransaction());
    reevaluateHover(canvas);
    const auto afterMove = canvas.startTick();
    const auto previewFrame = frames.size();
    QTRY_VERIFY_WITH_TIMEOUT(canvas.startTick() > afterMove + 60, 3000);
    if (atProjectTail)
        QTRY_VERIFY_WITH_TIMEOUT(canvas.endTick() > projectTail + 60, 3000);
    QTRY_VERIFY(frames.size() > previewFrame);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), model);
    QTest::keyClick(canvas.window(), Qt::Key_Escape);
    TestSupport::trackMouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, edge);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    if (atProjectTail)
        QVERIFY(canvas.endTick() <= projectTail + 1.0);
    const auto stoppedAt = canvas.startTick();
    QTest::qWait(80);
    QCOMPARE(canvas.startTick(), stoppedAt);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::trackFileDropImportsAtTheChosenSlot_data() {
    QTest::addColumn<bool>("append");
    QTest::addColumn<bool>("belowContent");
    QTest::newRow("existing-track") << false << false;
    QTest::newRow("append-track") << true << false;
    // The empty area below the append row belongs to it.
    QTest::newRow("below-the-append-slot") << true << true;
}

void NativeDesktopTests::trackFileDropImportsAtTheChosenSlot() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    QFETCH(bool, append);
    QFETCH(bool, belowContent);
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    const auto path = fixture.application.directory.filePath(QStringLiteral("drop.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.125f)));
    QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(fixture.host->isActive());
    auto *list = fixture.editor->trackList();
    QVERIFY(list);
    QCOMPARE(list->trackCount(), 2);
    auto *model = fixture.application.context->m_appModel;
    const auto tracksBefore = model->tracks();
    const auto before = fixture.runtime().documentVersion();
    const auto local = fixture.point(960, append ? (belowContent ? 3 : 2) : 1);
    QVERIFY(canvas.boundingRect().contains(local));
    const auto position = canvas.mapToScene(local).toPoint();
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(path)});
    QDragEnterEvent preview(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas.window(), &preview);
    QVERIFY(preview.isAccepted());
    const auto previewFrame = frames.size();
    QTRY_VERIFY(frames.size() > previewFrame);
    QCOMPARE(model->tracks(), tracksBefore);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QDragLeaveEvent leave;
    QApplication::sendEvent(canvas.window(), &leave);
    QVERIFY(leave.isAccepted());
    QVERIFY(!historyManager->canUndo());
    QDragEnterEvent enter(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas.window(), &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas.window(), &move);
    QVERIFY(move.isAccepted());
    QDropEvent drop(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas.window(), &drop);
    QVERIFY(drop.isAccepted());
    QTRY_COMPARE(model->tracks().size(), append ? 3 : 2);
    QTRY_COMPARE(model->tracks().last()->clips().count(), 1);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    auto *audio = dynamic_cast<AudioClip *>(*model->tracks().last()->clips().begin());
    QVERIFY(audio);
    QCOMPARE(audio->audioInfo().frames, 4800);
    QCOMPARE(audio->start() + audio->clipStart(), 960);
    QCOMPARE(audio->playLengthMs(), 100.0);
    QTRY_COMPARE(list->trackCount(), append ? 3 : 2);
    const auto audioId = audio->id();
    historyManager->undo();
    QCOMPARE(model->tracks(), tracksBefore);
    QCOMPARE(model->tracks().last()->clips().count(), 0);
    QTRY_COMPARE(list->trackCount(), 2);
    QVERIFY(!model->findClipById(audioId));
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::draggingFilesScrollsUntilThePointerLeaves() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("The track canvas requires a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    TestSupport::placeWindowOnScreen(*fixture.host, {1200, 500});
    QTRY_VERIFY(fixture.host->isActive());
    QSignalSpy frames(&canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorCanvasItem::backendFailed);
    QVERIFY(canvas.setViewScale(2, 4));
    QVERIFY(canvas.centerAt(1920, 1));
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    const auto path = fixture.application.directory.filePath(QStringLiteral("scroll-drop.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.125f)));
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(path)});
    const auto localStart = fixture.point(960, 1);
    const auto localEdge = QPoint(localStart.x(), qRound(canvas.height()) - 2);
    QVERIFY(canvas.boundingRect().contains(localStart));
    const auto start = canvas.mapToScene(localStart).toPoint();
    const auto edge = canvas.mapToScene(localEdge).toPoint();
    auto *window = fixture.host.get();
    QVERIFY(window);
    const auto oldCursor = QCursor::pos();
    const auto release = qScopeGuard([&] {
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, edge);
        QCursor::setPos(oldCursor);
    });
    QCursor::setPos(window->mapToGlobal(edge));
    QCoreApplication::processEvents();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
    QVERIFY(QGuiApplication::mouseButtons().testFlag(Qt::LeftButton));
    const auto model = TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    const auto before = fixture.runtime().documentVersion();
    QDragEnterEvent enter(start, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(window, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(edge, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(window, &move);
    QVERIFY(move.isAccepted());
    const auto initialOffset = canvas.logicalVisibleRect().top();
    QTRY_VERIFY_WITH_TIMEOUT(canvas.logicalVisibleRect().top() > initialOffset + 4, 3000);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), model);
    QDragLeaveEvent leave;
    QApplication::sendEvent(window, &leave);
    QVERIFY(leave.isAccepted());
    const auto stoppedOffset = canvas.logicalVisibleRect().top();
    QTest::qWait(80);
    QCOMPARE(canvas.logicalVisibleRect().top(), stoppedOffset);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());
}
