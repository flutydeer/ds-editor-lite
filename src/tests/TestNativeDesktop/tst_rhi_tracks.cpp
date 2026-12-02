#include "tst_native_desktop.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/PointerInput.h"

#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/TrackEditor/TracksRhiWidget.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "UI/Views/TrackEditor/TracksGraphicsView.h"
#include "UI/Views/Common/TimelineView.h"
#include "UI/Views/Common/EditorTouchGesture.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/ClipTitleInlineEdit.h"

#include <lite/History/ActionSequence.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QLineEdit>
#include <QMouseEvent>
#include <QHoverEvent>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QJsonArray>
#include <QMenu>
#include <QMimeData>
#include <QPointer>
#include <QScopeGuard>
#include <QScrollBar>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTimer>
#include <QTouchEvent>
#include <QWindow>
#include <QWheelEvent>
#include <QtTest/QTest>

#include <cmath>
#include <numbers>

namespace {
    struct TrackFixture {
        GuiDocumentFixture application;
        QPoint originalCursorPosition = QCursor::pos();
        std::unique_ptr<QWidget> host;
        QPointer<TracksRhiWidget> canvas;
        int clipId = -1;
        int firstTrackId = -1;
        int secondTrackId = -1;

        ~TrackFixture() {
            if (canvas) {
                QTest::keyClick(canvas.data(), Qt::Key_Escape);
                QTest::mouseRelease(canvas.data(), Qt::LeftButton, Qt::NoModifier,
                                    canvas->rect().center());
            }
            host.reset();
            QCursor::setPos(originalCursorPosition);
            if (application.context) {
                clipController->setClip(nullptr);
                trackController->setParentWidget(nullptr);
            }
        }

        Automation::CoreRuntime &runtime() const {
            return *application.context->m_coreRuntime;
        }

        Automation::CommandContext command() const {
            return {.expected = runtime().documentVersion(),
                    .source = Automation::InvocationSource::Test};
        }

        bool initialize(const QString &audioPath = {}, bool withEditor = false) {
            if (!application.initialize())
                return false;
            if (withEditor) {
                appOptions->developer()->editorRenderBackend =
                    DeveloperOption::EditorRenderBackend::RhiExperimental;
                host = std::make_unique<TrackEditorView>();
                canvas = host->findChild<TracksRhiWidget *>();
            } else {
                canvas = new TracksRhiWidget;
                host.reset(canvas.data());
            }
            if (!canvas) {
                application.error = QStringLiteral("The RHI track canvas was not created");
                return false;
            }
            auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
            Automation::ClipDraftDto clip;
            clip.properties.name = QStringLiteral("Movable phrase");
            clip.properties.start = 480;
            clip.properties.length = 1920;
            clip.properties.clipLen = 960;
            Automation::NoteDraftDto note;
            note.localStart = 120;
            note.length = 480;
            note.keyIndex = 60;
            note.lyric = QStringLiteral("la");
            note.language = QStringLiteral("eng");
            clip.notes = {note};
            if (!audioPath.isEmpty()) {
                clip.type = Automation::ClipDraftDto::Type::Audio;
                clip.notes.clear();
                clip.audioPath = audioPath;
                clip.properties.trimStartMs = 0;
                clip.properties.playLengthMs = 1000;
                clip.properties.materialLengthMs = 1000;
            }
            Automation::TrackDraftDto first;
            first.name = QStringLiteral("Source");
            first.clips.append(clip);
            Automation::TrackDraftDto second;
            second.name = QStringLiteral("Destination");
            document.tracks = {first, second};
            const auto created = runtime().documents().commitNewDocument(command(), document);
            if (!created) {
                application.error = created.getError().message;
                return false;
            }
            const auto tracks = application.context->m_appModel->tracks();
            firstTrackId = tracks[0]->id();
            secondTrackId = tracks[1]->id();
            clipId = (*tracks[0]->clips().begin())->id();
            host->resize(withEditor ? QSize(1200, 500) : QSize(1000, 400));
            host->show();
            host->activateWindow();
            canvas->setFocus();
            canvas->setViewScale(2.0, 1.0);
            canvas->centerAt(1920, 0.5);
            historyManager->reset();
            return true;
        }

        Clip *clip() const {
            return application.context->m_appModel->findClipById(clipId);
        }

        QPoint point(double tick, int trackIndex) const {
            return {qRound((tick - canvas->startTick()) * canvas->width() /
                           (canvas->endTick() - canvas->startTick())),
                    qRound((trackIndex + 0.5) * TracksEditorGlobal::trackHeight * canvas->scaleY() -
                           canvas->logicalVisibleRect().top())};
        }

        int trackOfClip() const {
            int index = -1;
            application.context->m_appModel->findClipById(clipId, index);
            return index;
        }
    };

    void moveWithButton(TracksRhiWidget &canvas, QPoint point,
                        Qt::KeyboardModifiers modifiers = {}) {
        // Native cursor events and auto-scroll must observe the synthetic drag position.
        QCursor::setPos(canvas.mapToGlobal(point));
        QCoreApplication::processEvents();
        QMouseEvent move(QEvent::MouseMove, QPointF(point), QPointF(canvas.mapToGlobal(point)),
                         Qt::NoButton, Qt::LeftButton, modifiers);
        QApplication::sendEvent(&canvas, &move);
    }

    void reevaluateHover(TracksRhiWidget &canvas) {
        // Layout and frame updates can re-evaluate hover while a button owns the drag.
        auto *item = canvas.rootObject();
        const auto idle = item->boundingRect().center();
        QHoverEvent hover(QEvent::HoverMove, idle, item->mapToGlobal(idle), idle);
        QCoreApplication::sendEvent(item, &hover);
    }
}

void NativeDesktopTests::quickArrangementMovesClipsAndTargetsFileDropsInSceneCoordinates() {
    GuiDocumentFixture app;
    QVERIFY2(app.initialize(), qPrintable(app.error));
    auto &runtime = *app.context->m_coreRuntime;
    const auto command = [&] {
        return Automation::CommandContext{.expected = runtime.documentVersion(),
                                          .source = Automation::InvocationSource::Test};
    };
    Automation::ClipDraftDto clip;
    clip.properties.name = QStringLiteral("Phrase");
    clip.properties.start = 480;
    clip.properties.length = clip.properties.clipLen = 960;
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::TrackDraftDto first, second;
    first.clips.append(clip);
    document.tracks = {first, second};
    QVERIFY(runtime.documents().commitNewDocument(command(), document));
    auto *model = app.context->m_appModel;
    const auto clipId = (*model->tracks().front()->clips().begin())->id();
    historyManager->reset();

    QQuickWindow window;
    window.resize(900, 330);
    auto *canvas = new TrackCanvasItem(window.contentItem());
    canvas->setPosition({31, 29});
    canvas->setSize({820, 260});
    QVERIFY(canvas->setViewScale(2.0, 1.0));
    QVERIFY(canvas->centerAt(1920, 0.5));
    window.show();
    window.requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto point = [&](int tick, int track) {
        return canvas->mapToScene({(tick - canvas->startTick()) * canvas->width() /
                                       (canvas->endTick() - canvas->startTick()),
                                   (track + 0.5) * TracksEditorGlobal::trackHeight * canvas->scaleY() -
                                       canvas->logicalVisibleRect().top()}).toPoint();
    };

    const auto before = runtime.documentVersion();
    QVERIFY(canvas->contains(canvas->mapFromScene(point(960, 0))));
    QVERIFY(canvas->contains(canvas->mapFromScene(point(1440, 1))));
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, point(960, 0));
    QTest::mouseMove(&window, point(1440, 1));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, point(1440, 1));
    int movedTrack = -1;
    auto *moved = model->findClipById(clipId, movedTrack);
    QVERIFY(moved);
    QCOMPARE(movedTrack, 1);
    QCOMPARE(moved->start(), 960);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    historyManager->undo();
    moved = model->findClipById(clipId, movedTrack);
    QVERIFY(moved);
    QCOMPARE(movedTrack, 0);
    QCOMPARE(moved->start(), 480);

    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(QStringLiteral("stereo.wav"))});
    std::optional<TrackDropSlot> destination;
    QList<QUrl> dropped;
    connect(canvas, &TrackCanvasItem::externalDropRequested, this,
            [&](const TrackDropSlot &slot, const QList<QUrl> &urls) {
                destination = slot;
                dropped = urls;
            });
    const auto site = point(1440, 1);
    QDragEnterEvent enter(site, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QGuiApplication::sendEvent(&window, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(site, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QGuiApplication::sendEvent(&window, &move);
    QDropEvent drop(site, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QGuiApplication::sendEvent(&window, &drop);
    QVERIFY(drop.isAccepted());
    QVERIFY(destination.has_value());
    QCOMPARE(destination->kind, TrackDropSlot::Kind::ExistingTrack);
    QCOMPARE(destination->trackIndex, 1);
    QCOMPARE(destination->snappedTick, 1440);
    QCOMPARE(dropped, mime.urls());
}

void NativeDesktopTests::coincidentClipsSelectTheVisibleClip() {
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    Automation::ClipDraftDto overlay;
    overlay.properties.name = QStringLiteral("Upper phrase");
    overlay.properties.start = 360;
    overlay.properties.clipStart = 120;
    overlay.properties.length = 1920;
    overlay.properties.clipLen = 960;
    const auto added = fixture.runtime().project().insertClips(
        fixture.command(), {{.trackId = Automation::TrackId(fixture.firstTrackId), .clip = overlay}});
    QVERIFY(added);
    const int upperId = added.get().affectedObjects.first().value;
    const auto point = fixture.point(720, 0);
    QVERIFY(fixture.canvas->rect().contains(point));
    QTest::mouseClick(fixture.canvas, Qt::LeftButton, Qt::NoModifier, point);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{upperId});
    historyManager->undo();
    QTest::mouseClick(fixture.canvas, Qt::LeftButton, Qt::NoModifier, point);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
}

void NativeDesktopTests::rhiTrackNavigationKeepsTheCanvasAndTrackListAligned() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    const auto backend = appOptions->developer()->editorRenderBackend;
    const auto restore =
        qScopeGuard([&] { appOptions->developer()->editorRenderBackend = backend; });
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    QList<Automation::TrackDraftDto> additionalTracks(6);
    for (int index = 0; index < additionalTracks.size(); ++index)
        additionalTracks[index].name = QStringLiteral("Extra track %1").arg(index + 1);
    QVERIFY(fixture.runtime().project().insertTracks(fixture.command(), 2, additionalTracks));
    historyManager->reset();
    auto *canvas = fixture.canvas.data();
    auto *timeline = fixture.host->findChild<TimelineView *>();
    auto *tracks = fixture.host->findChild<TrackListView *>();
    QVERIFY(timeline && tracks);
    TestSupport::placeWindowOnScreen(*fixture.host, {1200, 500});
    QTRY_VERIFY(fixture.host->isActiveWindow());
    QVERIFY(canvas->setViewScale(2.0, 2.0));
    QVERIFY(canvas->centerAt(1920, 3));
    QSignalSpy frames(canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(canvas, &EditorRhiWidget::backendFailed);
    canvas->requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    const auto before = fixture.runtime().documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    const auto wheel = [](QWidget &target, int delta, Qt::KeyboardModifiers modifiers = {}) {
        const auto point = target.rect().center();
        QWheelEvent event(point, target.mapToGlobal(point), {}, {0, delta}, Qt::NoButton, modifiers,
                          Qt::NoScrollPhase, false);
        event.setAccepted(false);
        QApplication::sendEvent(&target, &event);
        return event.isAccepted();
    };

    const auto horizontalScale = canvas->scaleX();
    QVERIFY(wheel(*timeline, 120));
    QTRY_VERIFY(canvas->scaleX() > horizontalScale);
    const auto horizontalStart = canvas->startTick();
    QVERIFY(wheel(*canvas, -120, Qt::ShiftModifier));
    QTRY_VERIFY(canvas->startTick() > horizontalStart);

    const auto verticalScale = canvas->scaleY();
    const auto rowHeight = tracks->visualItemRect(tracks->item(3)).height();
    QVERIFY(wheel(*tracks->viewport(), 120, Qt::AltModifier));
    QTRY_VERIFY(canvas->scaleY() > verticalScale);
    QTRY_VERIFY(tracks->visualItemRect(tracks->item(3)).height() > rowHeight);
    const auto offset = canvas->logicalVisibleRect().top();
    QVERIFY(wheel(*tracks->viewport(), -120));
    QTRY_VERIFY(canvas->logicalVisibleRect().top() > offset);
    QTRY_COMPARE(tracks->verticalScrollBar()->value(), qRound(canvas->logicalVisibleRect().top()));
    const auto scrolled = canvas->logicalVisibleRect().top();
    QVERIFY(wheel(*canvas, 120));
    QTRY_VERIFY(canvas->logicalVisibleRect().top() < scrolled);
    QTRY_COMPARE(tracks->verticalScrollBar()->value(), qRound(canvas->logicalVisibleRect().top()));

    const auto center = canvas->rect().center();
    auto *device = QTest::createTouchDevice();
    TestSupport::WidgetTouchSequence touch(*canvas, device);
    bool fingersDown = false;
    const auto releaseFingers = qScopeGuard([&] {
        if (fingersDown) {
            QTouchEvent cancel(QEvent::TouchCancel, device);
            QApplication::sendEvent(canvas, &cancel);
            touch.release(0, center - QPoint(75, 45)).release(1, center + QPoint(75, 45)).commit();
        }
    });
    touch.press(0, center - QPoint(50, 30)).press(1, center + QPoint(50, 30)).commit();
    fingersDown = true;
    // Touch takes ownership from the preceding wheel animation before anchoring the pinch.
    const auto oldScaleX = canvas->scaleX();
    const auto oldScaleY = canvas->scaleY();
    const auto tickAtCenter = canvas->startTick() + center.x() *
                                                        (canvas->endTick() - canvas->startTick()) /
                                                        canvas->width();
    const auto sceneYAtCenter = (canvas->logicalVisibleRect().top() + center.y()) / oldScaleY;
    touch.move(0, center - QPoint(75, 45)).move(1, center + QPoint(75, 45)).commit();
    QTRY_VERIFY(canvas->scaleX() > oldScaleX && canvas->scaleY() > oldScaleY);
    const auto zoomedTick = canvas->startTick() + center.x() *
                                                      (canvas->endTick() - canvas->startTick()) /
                                                      canvas->width();
    const auto zoomedY = (canvas->logicalVisibleRect().top() + center.y()) / canvas->scaleY();
    const auto horizontalPixelError = qAbs(zoomedTick - tickAtCenter) * canvas->width() /
                                      (canvas->endTick() - canvas->startTick());
    const auto verticalPixelError = qAbs(zoomedY - sceneYAtCenter) * canvas->scaleY();
    const auto pixelTolerance = 1.0 / canvas->devicePixelRatioF();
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
    QTRY_COMPARE(tracks->verticalScrollBar()->value(), qRound(canvas->logicalVisibleRect().top()));
    touch.release(0, center - QPoint(75, 45)).release(1, center + QPoint(75, 45)).commit();
    fingersDown = false;

    tracks->setFocus();
    QTest::keyClick(tracks, Qt::Key_Home);
    QTRY_COMPARE(tracks->currentRow(), 0);
    for (int index = 1; index < tracks->trackCount(); ++index)
        QTest::keyClick(tracks, Qt::Key_Down);
    QTRY_COMPARE(tracks->currentRow(), tracks->trackCount() - 1);
    QTRY_COMPARE(qRound(canvas->logicalVisibleRect().top()), tracks->verticalScrollBar()->value());
    const auto previousFrame = frames.size();
    canvas->requestFrame();
    QTRY_VERIFY(frames.size() > previousFrame);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::trackRubberBandScrollsPastPartiallyVisibleClips_data() {
    QTest::addColumn<bool>("useRhi");
    QTest::newRow("graphics-view") << false;
    QTest::newRow("rhi") << true;
}

void NativeDesktopTests::trackRubberBandScrollsPastPartiallyVisibleClips() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("Track selection requires a native window backend");
    QFETCH(bool, useRhi);
    GuiDocumentFixture application;
    QVERIFY2(application.initialize(), qPrintable(application.error));
    const auto backend = appOptions->developer()->editorRenderBackend;
    const auto originalCursor = QCursor::pos();
    const auto restore = qScopeGuard([&] {
        trackController->setParentWidget(nullptr);
        appOptions->developer()->editorRenderBackend = backend;
        QCursor::setPos(originalCursor);
    });
    appOptions->developer()->editorRenderBackend =
        useRhi ? DeveloperOption::EditorRenderBackend::RhiExperimental
               : DeveloperOption::EditorRenderBackend::Legacy;
    TrackEditorView editor;
    auto *rhi = editor.findChild<TracksRhiWidget *>();
    auto *graphics = editor.findChild<TracksGraphicsView *>();
    auto *list = editor.findChild<TrackListView *>();
    QVERIFY(list && (useRhi ? rhi != nullptr : graphics != nullptr));
    QWidget *surface = useRhi ? static_cast<QWidget *>(rhi) : graphics->viewport();
    const EditorTouchTarget *hitTarget =
        useRhi ? static_cast<EditorTouchTarget *>(qobject_cast<TrackCanvasItem *>(rhi->rootObject()))
               : graphics;
    QVERIFY(hitTarget);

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
    editor.activateWindow();
    QTRY_VERIFY(editor.isActiveWindow());
    trackController->setSelectedTrackIndex(0);
    QVERIFY(editor.setViewScale(2.0, 2.0));
    QVERIFY(editor.centerAt(clip.properties.clipLen, 6));
    // Leave half a row visible. Extending the rectangle into it must not reveal the whole row.
    constexpr int firstVisibleRow = 5;
    const auto rowHeight = list->visualItemRect(list->item(firstVisibleRow)).height();
    auto *scroll = list->verticalScrollBar();
    const int initialOffset = firstVisibleRow * rowHeight + rowHeight / 2;
    scroll->setValue(initialOffset);
    QCOMPARE(scroll->value(), initialOffset);
    auto *window = editor.windowHandle();
    const auto clipEnd = surface->width() / 2;
    const QPoint start(clipEnd + 35, surface->height() - 28);
    const auto pressRow = list->indexAt(QPoint(1, start.y())).row();
    const auto press = surface->mapTo(&editor, start);
    const auto inside = surface->mapTo(&editor, QPoint(clipEnd - 35, rowHeight / 2 - 5));
    const auto edge = surface->mapTo(&editor, QPoint(clipEnd - 35, 24));
    QSignalSpy trackChanges(appStatus, &AppStatus::selectedTrackIndexChanged);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, press);
    const auto release = qScopeGuard([&] {
        if (QGuiApplication::mouseButtons().testFlag(Qt::LeftButton))
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, edge);
    });
    QTest::mouseMove(window, inside);
    QCOMPARE(scroll->value(), initialOffset);
    QCursor::setPos(editor.mapToGlobal(edge));
    QTest::mouseMove(window, edge);
    if (useRhi)
        reevaluateHover(*rhi);
    QTRY_COMPARE_WITH_TIMEOUT(scroll->value(), 0, 7000);
    QCOMPARE(hitTarget->touchContentAt({clipEnd - 10.0, 40.0}),
             EditorTouchTarget::ContentHit::Selected);
    QVERIFY(trackChanges.isEmpty());
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, edge);
    const auto &tracks = appModel->tracks();
    const auto selected = appStatus->selectedClips.get();
    QVERIFY(selected.contains((*tracks.at(firstVisibleRow)->clips().begin())->id()));
    QVERIFY(selected.contains((*tracks.constFirst()->clips().begin())->id()));
    QCOMPARE(list->currentRow(), pressRow);
}

void NativeDesktopTests::rhiClipDragScrollsAtTheEdgeAndStopsOnCancel_data() {
    QTest::addColumn<bool>("atProjectTail");
    QTest::newRow("inside-project") << false;
    QTest::newRow("past-project-tail") << true;
}

void NativeDesktopTests::rhiClipDragScrollsAtTheEdgeAndStopsOnCancel() {
    QFETCH(bool, atProjectTail);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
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
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(canvas.isActiveWindow());
    const auto oldCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(oldCursor); });
    const auto before = fixture.runtime().documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    const auto press = fixture.point(fixture.clip()->start() + 480, 0);
    const auto edge = QPoint(canvas.width() - 2, press.y());
    QVERIFY(canvas.rect().contains(press));
    QVERIFY(canvas.windowHandle());
    const auto release = qScopeGuard(
        [&] { QTest::mouseRelease(canvas.windowHandle(), Qt::LeftButton, Qt::NoModifier, edge); });
    QTest::mousePress(canvas.windowHandle(), Qt::LeftButton, Qt::NoModifier, press);
    QCursor::setPos(canvas.mapToGlobal(edge));
    QTest::mouseMove(canvas.windowHandle(), edge);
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
    QTest::keyClick(&canvas, Qt::Key_Escape);
    QTest::mouseRelease(canvas.windowHandle(), Qt::LeftButton, Qt::NoModifier, edge);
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

void NativeDesktopTests::rhiClipDragCommitsAcrossTracksAndUndoRestoresView_data() {
    QTest::addColumn<bool>("useTouch");
    QTest::newRow("mouse") << false;
    QTest::newRow("touch") << true;
}

void NativeDesktopTests::rhiClipDragCommitsAcrossTracksAndUndoRestoresView() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    QFETCH(bool, useTouch);
    QString backendError;
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    connect(&canvas, &EditorRhiWidget::backendFailed, &canvas,
            [&](const QString &reason) { backendError = reason; });
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty() || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTRY_VERIFY(canvas.isActiveWindow());
    QVERIFY(failed.isEmpty());
    const auto before = fixture.runtime().documentVersion();
    const auto press = fixture.point(960, 0);
    const auto release = fixture.point(1440, 1);
    QVERIFY(canvas.rect().contains(press));
    QVERIFY(canvas.rect().contains(release));
    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(&canvas, device, false);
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
            QTest::mousePress(&canvas, Qt::LeftButton, Qt::AltModifier, press);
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
            QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, release);
        }
    };
    if (useTouch) {
        const auto original =
            TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
        const auto startTick = canvas.startTick();
        const auto panEnd = press - QPoint(40, 0);
        QVERIFY(canvas.rect().contains(panEnd));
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
        QVERIFY(editSessionManager->hasActiveTransaction());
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
    QVERIFY(editSessionManager->hasActiveTransaction());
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
    canvas.resize(originalSize.width(), 200);
    QVERIFY(canvas.setViewScale(32.0, 8.0));
    QVERIFY(canvas.centerAt(1440, 1));
    QTRY_VERIFY(frames.size() > fitFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::ScrollRequired);
    const auto zoomed = canvas.viewState();
    fitFrame = frames.size();
    QVERIFY(canvas.revealFocus(focus, false));
    QVERIFY(canvas.scaleX() < zoomed.horizontalScale);
    QVERIFY(canvas.scaleY() < zoomed.verticalScale);
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    QTRY_VERIFY(frames.size() > fitFrame || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QCOMPARE(fixture.runtime().documentVersion(), editedVersion);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), editedModel);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    fitFrame = frames.size();
    canvas.resize(originalSize);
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
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});

    frameCount = frames.size();
    QVERIFY(fixture.runtime().history().redo(fixture.command()));
    QCOMPARE(fixture.trackOfClip(), 1);
    QCOMPARE(fixture.clip()->start(), 960);
    QTRY_VERIFY(frames.size() > frameCount || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(1440, 1));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 3);
    frameCount = frames.size();
    QVERIFY(fixture.runtime().project().moveTracks(
        fixture.command(), {Automation::TrackId(fixture.secondTrackId)}, 0));
    QCOMPARE(fixture.trackOfClip(), 0);
    QTRY_VERIFY(frames.size() > frameCount || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    appStatus->selectedClips = {};
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(1440, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    frameCount = frames.size();
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(fixture.trackOfClip(), 1);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), editedModel);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    QTRY_VERIFY(frames.size() > frameCount || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    appStatus->selectedClips = {};
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(1440, 1));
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

void NativeDesktopTests::rhiCtrlDragCopiesTheClipAndSelectsTheCopy() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(canvas.isActiveWindow());
    QVERIFY(failed.isEmpty());
    const auto before = fixture.runtime().documentVersion();
    const auto original = TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    auto *clip = fixture.clip();
    QVERIFY(clip);
    const auto originalStart = clip->start();
    const auto press = fixture.point(720, 0);
    const auto release = fixture.point(1200, 1);
    QVERIFY(canvas.rect().contains(press));
    QVERIFY(canvas.rect().contains(release));

    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    // A Ctrl click that never moves still deselects, and only on release.
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::ControlModifier, press);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::ControlModifier, press);
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), original);

    // Ctrl held before the press copies as well, the way the other DAWs do it.
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::ControlModifier, press);
    moveWithButton(canvas, release, Qt::ControlModifier);
    QCOMPARE(clip->start(), originalStart);
    QCOMPARE(fixture.trackOfClip(), 0);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), original);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::ControlModifier, release);
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    QCOMPARE(clip->start(), originalStart);
    QCOMPARE(fixture.trackOfClip(), 0);
    const auto &tracks = fixture.application.context->m_appModel->tracks();
    QCOMPARE(tracks[1]->clips().count(), 1);
    auto *copy = *tracks[1]->clips().begin();
    QVERIFY(copy && copy->id() != fixture.clipId);
    const auto copyId = copy->id();
    QCOMPARE(copy->start(), originalStart + 480);
    // The copies replace the selection, so the next gesture grabs them.
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{copyId});
    QCOMPARE(appStatus->activeClipId.get(), copyId);
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), original);

    // Ctrl pressed mid-drag reaches the preview without any pointer event.
    const auto afterUndo = fixture.runtime().documentVersion();
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, press);
    moveWithButton(canvas, release);
    QTest::keyPress(&canvas, Qt::Key_Control);
    QCOMPARE(clip->start(), originalStart);
    QCOMPARE(fixture.trackOfClip(), 0);
    QCOMPARE(fixture.runtime().documentVersion(), afterUndo);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), original);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, release);
    QTest::keyRelease(&canvas, Qt::Key_Control);
    QCOMPARE(clip->start(), originalStart);
    QCOMPARE(fixture.trackOfClip(), 0);
    QCOMPARE(tracks[1]->clips().count(), 1);
    copy = *tracks[1]->clips().begin();
    QVERIFY(copy && copy->id() != fixture.clipId);
    QCOMPARE(copy->start(), originalStart + 480);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{copy->id()});
    const auto secondCopyId = copy->id();
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), original);
    QVERIFY(!fixture.application.context->m_appModel->findClipById(secondCopyId));
}

void NativeDesktopTests::rhiClipResizeCommitsOrCancels_data() {
    QTest::addColumn<bool>("leftEdge");
    QTest::newRow("extend-right-and-undo") << false;
    QTest::newRow("trim-left-and-cancel") << true;
}

void NativeDesktopTests::rhiClipResizeCommitsOrCancels() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    QFETCH(bool, leftEdge);
    QString backendError;
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    connect(&canvas, &EditorRhiWidget::backendFailed, &canvas,
            [&](const QString &reason) { backendError = reason; });
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty() || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTRY_VERIFY(canvas.isActiveWindow());
    const auto before = fixture.runtime().documentVersion();
    const auto press = fixture.point(leftEdge ? 481 : 1439, 0);
    const auto release = fixture.point(leftEdge ? 721 : 1679, 0);
    QVERIFY(canvas.rect().contains(press));
    QVERIFY(canvas.rect().contains(release));
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::AltModifier, press);
    moveWithButton(canvas, release, Qt::AltModifier);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.clip()->clipStart(), 0);
    QCOMPARE(fixture.clip()->clipLen(), 960);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    if (leftEdge) {
        QTest::keyClick(&canvas, Qt::Key_Escape);
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, release);
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
    } else {
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, release);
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

void NativeDesktopTests::rhiTrackMenuPasteAndSelectionUseTheFullEditor_data() {
    QTest::addColumn<bool>("audioSource");
    QTest::addColumn<bool>("missingAudio");
    QTest::addColumn<bool>("edgeScroll");
    QTest::addColumn<bool>("touchSelection");
    QTest::newRow("singing-clip") << false << false << false << false;
    QTest::newRow("audio-clip") << true << false << false << false;
    QTest::newRow("missing-audio-clip") << true << true << false << false;
    QTest::newRow("selection-scrolls-to-an-offscreen-clip") << false << false << true << false;
    QTest::newRow("touch-edge-selection-can-be-canceled") << false << false << true << true;
}

void NativeDesktopTests::rhiTrackMenuPasteAndSelectionUseTheFullEditor() {
    QFETCH(bool, audioSource);
    QFETCH(bool, missingAudio);
    QFETCH(bool, edgeScroll);
    QFETCH(bool, touchSelection);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    TrackFixture fixture;
    QString audioPath;
    if (audioSource) {
        QVERIFY(fixture.application.directory.isValid());
        audioPath = fixture.application.directory.filePath(QStringLiteral("clipboard.wav"));
        if (!missingAudio)
            QVERIFY(TestSupport::writeWave(audioPath, QVector<float>(48000, 0.25f)));
    }
    QVERIFY2(fixture.initialize(audioPath, true), qPrintable(fixture.application.error));
    if (audioSource) {
        const auto *audio = dynamic_cast<AudioClip *>(fixture.clip());
        QVERIFY(audio);
        if (missingAudio) {
            QTRY_COMPARE(audio->pathStatus(), AudioClip::PathStatus::Missing);
            QVERIFY(audio->audioInfo().peakCache.isEmpty());
        } else {
            QTRY_VERIFY(!audio->audioInfo().peakCache.isEmpty() && taskManager->tasks().isEmpty());
        }
    }
    auto &canvas = *fixture.canvas;
    const auto previousCursor = QCursor::pos();
    const auto restore = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    const auto previousTouchLogging = appOptions->developer()->logTouchEvents;
    if (touchSelection)
        appOptions->developer()->logTouchEvents = true;
    const auto restoreTouchLogging =
        qScopeGuard([&] { appOptions->developer()->logTouchEvents = previousTouchLogging; });
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QVERIFY(failed.isEmpty());
    QTRY_VERIFY(fixture.host->isActiveWindow());
    int offscreenClipId = -1;
    if (edgeScroll) {
        Automation::ClipDraftDto draft;
        draft.clientRef = QStringLiteral("offscreen-clip");
        draft.properties.name = QStringLiteral("Beyond the initial viewport");
        draft.properties.start = static_cast<int>(std::ceil(canvas.endTick())) + 480;
        draft.properties.length = 960;
        draft.properties.clipLen = 960;
        const auto inserted = fixture.runtime().project().insertClips(
            fixture.command(), {
                                   {Automation::TrackId(fixture.firstTrackId), draft}
        });
        QVERIFY(inserted);
        QCOMPARE(inserted.get().createdObjects.size(), 1);
        offscreenClipId = inserted.get().createdObjects.first().object.value;
        historyManager->reset();
    }
    const auto before = fixture.runtime().documentVersion();
    auto *destination = fixture.application.context->m_appModel->tracks().last();
    TrackEditorMenuContext requested;
    connect(&canvas, &TracksRhiWidget::contextMenuRequested, &canvas,
            [&](const TrackEditorMenuContext &context) { requested = context; });
    const auto menu = [&](QPoint position, const QString &text, bool commit, bool preview) {
        bool entered = false;
        QTimer respond;
        respond.setSingleShot(true);
        connect(&respond, &QTimer::timeout, &canvas, [&] {
            auto *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(popup);
            const auto close = qScopeGuard([&] { popup->close(); });
            entered = true;
            QAction *action = nullptr;
            for (auto *candidate : popup->actions()) {
                if (candidate->text() == text)
                    action = candidate;
            }
            QVERIFY(action && action->isEnabled());
            const auto actionRect = popup->actionGeometry(action);
            const auto target = actionRect.center();
            QCOMPARE(popup->actionAt(target), action);
            if (preview) {
                const auto rendered = frames.size();
                // QMenu ignores movement near its initial popup position.
                const auto approach = QPoint(actionRect.left() + 1, target.y());
                TestSupport::hoverWidget(*popup, approach);
                TestSupport::hoverWidget(*popup, target);
                QMouseEvent hover(QEvent::MouseMove, QPointF(target),
                                  QPointF(popup->mapToGlobal(target)), Qt::NoButton, Qt::NoButton,
                                  Qt::NoModifier);
                QApplication::sendEvent(popup, &hover);
                QTRY_VERIFY2(popup->activeAction() == action,
                             qPrintable(QStringLiteral("Expected %1; active %2; visible %3")
                                            .arg(action->text(), popup->activeAction()
                                                                     ? popup->activeAction()->text()
                                                                     : QStringLiteral("none"))
                                            .arg(popup->isVisible())));
                QTRY_VERIFY(frames.size() > rendered);
                QCOMPARE(destination->clips().count(), 0);
                QCOMPARE(fixture.runtime().documentVersion(), before);
                QVERIFY(!historyManager->canUndo());
            }
            if (commit)
                TestSupport::clickWidget(*popup, target);
            else
                QTest::keyClick(popup, Qt::Key_Escape);
        });
        TestSupport::hoverWidget(canvas, position);
        const auto global = canvas.mapToGlobal(position);
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(position), QPointF(global),
                          Qt::RightButton, Qt::RightButton, Qt::NoModifier);
        QApplication::sendEvent(&canvas, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(position), QPointF(global),
                            Qt::RightButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&canvas, &release);
        QCOMPARE(appStatus->selectedClips.get(),
                 preview ? QList<int>{} : QList<int>{fixture.clipId});
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        QContextMenuEvent event(QContextMenuEvent::Mouse, position, global);
        respond.start(0);
        QApplication::sendEvent(&canvas, &event);
        QVERIFY(entered);
    };
    menu(fixture.point(960, 0), TrackEditorContextMenuController::tr("&Copy"), true, false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(requested.target, audioSource ? TrackEditorMenuContext::Target::AudioClip
                                           : TrackEditorMenuContext::Target::SingingClip);
    QCOMPARE(requested.clipId, fixture.clipId);
    for (bool commit : {false, true}) {
        menu(fixture.point(2180, 1), TrackEditorContextMenuController::tr("&Paste"), commit, true);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(requested.target, TrackEditorMenuContext::Target::Background);
        QCOMPARE(requested.trackIndex, 1);
        QCOMPARE(destination->clips().count(), commit ? 1 : 0);
    }
    auto *pasted = *destination->clips().begin();
    QVERIFY(pasted);
    QCOMPARE(pasted->start(), requested.snappedTick);
    QCOMPARE(pasted->clipLen(), fixture.clip()->clipLen());
    if (audioSource) {
        const auto *audio = dynamic_cast<AudioClip *>(pasted);
        QVERIFY(audio);
        QCOMPARE(audio->path(), audioPath);
        if (missingAudio) {
            QTRY_COMPARE(audio->pathStatus(), AudioClip::PathStatus::Missing);
            QVERIFY(audio->audioInfo().peakCache.isEmpty());
        } else {
            QTRY_VERIFY(!audio->audioInfo().peakCache.isEmpty() && taskManager->tasks().isEmpty());
        }
        QCOMPARE(audio->trimStartMs(), 0.0);
        QCOMPARE(audio->playLengthMs(), 1000.0);
    } else {
        const auto *singing = dynamic_cast<SingingClip *>(pasted);
        QVERIFY(singing);
        QCOMPARE(singing->notes().count(), 1);
        QCOMPARE((*singing->notes().begin())->lyric(), QStringLiteral("la"));
    }
    const auto pastedId = pasted->id();
    const auto *pasteUndo = historyManager->nextUndoEntry();
    QVERIFY(pasteUndo && pasteUndo->focusTransition());
    canvas.setSceneLength(64000);
    QVERIFY(canvas.centerAt(40000, 0));
    const auto focus = pasteUndo->focusTransition()->after;
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::ScrollRequired);
    QVERIFY(canvas.revealFocus(focus, false));
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    QVERIFY(canvas.centerAt(1920, 0.5));
    const auto selectFrom = fixture.point(240, 0);
    const auto selectTo = edgeScroll ? QPoint(canvas.width() - 2, fixture.point(3300, 1).y())
                                     : fixture.point(3300, 1);
    const auto beforeSelection = fixture.runtime().documentVersion();
    const auto selectionContent =
        TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    auto *inputWindow = canvas.window()->windowHandle();
    QVERIFY(inputWindow);
    const auto inputPosition = [&](const QPoint &position) {
        return inputWindow->mapFromGlobal(canvas.mapToGlobal(position));
    };
    fixture.host->activateWindow();
    QTRY_VERIFY(fixture.host->isActiveWindow());
    auto *touchDevice = QTest::createTouchDevice();
    auto sequence = QTest::touchEvent(inputWindow, touchDevice, false);
    bool selecting = false;
    const auto finishSelection = qScopeGuard([&] {
        if (!selecting)
            return;
        if (touchSelection) {
            QTouchEvent cancel(QEvent::TouchCancel, touchDevice);
            QApplication::sendEvent(&canvas, &cancel);
            sequence.release(0, inputPosition(selectTo)).commit();
        } else {
            QTest::mouseRelease(inputWindow, Qt::LeftButton, Qt::NoModifier,
                                inputPosition(selectTo));
        }
    });
    if (touchSelection) {
        QVERIFY(!EditorPointer::isTouchStreamActive());
        sequence.press(0, inputPosition(selectFrom)).commit();
        selecting = true;
        QTRY_VERIFY_WITH_TIMEOUT(EditorPointer::isTouchStreamActive(),
                                 static_cast<int>(EditorTouchGesture::Config{}.longPressMs) + 50);
    } else if (edgeScroll) {
        QTest::mousePress(inputWindow, Qt::LeftButton, Qt::NoModifier, inputPosition(selectFrom));
    } else {
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, selectFrom);
    }
    selecting = true;
    if (touchSelection)
        sequence.move(0, inputPosition(selectTo)).commit();
    else
        moveWithButton(canvas, selectTo);
    if (edgeScroll) {
        const auto initialOffset = canvas.startTick();
        const auto *offscreenClip = appModel->findClipById(offscreenClipId);
        QVERIFY(offscreenClip);
        const auto targetTick = offscreenClip->start() + offscreenClip->clipLen() / 2;
        const auto *trackCanvas = qobject_cast<TrackCanvasItem *>(canvas.rootObject());
        QVERIFY(trackCanvas);
        const EditorTouchTarget &hitTarget = *trackCanvas;
        const auto previewIncludesClip = [&] {
            const auto point = fixture.point(targetTick, 0);
            return canvas.rect().contains(point) &&
                   hitTarget.touchContentAt(point) == EditorTouchTarget::ContentHit::Selected;
        };
        QTRY_VERIFY2_WITH_TIMEOUT(
            previewIncludesClip(),
            qPrintable(QStringLiteral("Edge selection stalled: touch=%1, active=%2, ticks=%3..%4, "
                                      "target=%5")
                           .arg(EditorPointer::isTouchStreamActive())
                           .arg(fixture.host->isActiveWindow())
                           .arg(canvas.startTick())
                           .arg(canvas.endTick())
                           .arg(targetTick)),
            3000);
        QVERIFY(canvas.startTick() > initialOffset);
        QVERIFY(appStatus->selectedClips.get().isEmpty());
    }
    QCOMPARE(fixture.runtime().documentVersion(), beforeSelection);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel),
             selectionContent);
    if (touchSelection) {
        QTouchEvent cancel(QEvent::TouchCancel, touchDevice);
        cancel.setAccepted(false);
        QApplication::sendEvent(&canvas, &cancel);
        QVERIFY(cancel.isAccepted());
        sequence.release(0, inputPosition(selectTo)).commit();
    } else if (edgeScroll) {
        QTest::mouseRelease(inputWindow, Qt::LeftButton, Qt::NoModifier, inputPosition(selectTo));
    } else {
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, selectTo);
    }
    selecting = false;
    const auto selection = appStatus->selectedClips.get();
    if (touchSelection) {
        QVERIFY(selection.isEmpty());
    } else {
        QCOMPARE(selection.size(), edgeScroll ? 3 : 2);
        QVERIFY(selection.contains(fixture.clipId) && selection.contains(pastedId));
        if (edgeScroll)
            QVERIFY(selection.contains(offscreenClipId));
    }
    if (edgeScroll) {
        const auto stoppedAt = canvas.startTick();
        QTest::qWait(80);
        QCOMPARE(canvas.startTick(), stoppedAt);
        QVERIFY(!editSessionManager->hasActiveTransaction());
    }
    QCOMPARE(historyManager->nextUndoEntry(), pasteUndo);
    const auto beforeUndoFrame = frames.size();
    historyManager->undo();
    QCOMPARE(destination->clips().count(), 0);
    QVERIFY(!fixture.application.context->m_appModel->findClipById(pastedId));
    QVERIFY(!historyManager->canUndo());
    QTRY_VERIFY(frames.size() > beforeUndoFrame);
    const auto beforeReveal = fixture.runtime().documentVersion();
    const auto modelBeforeReveal =
        TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    const auto beforeRevealFrame = frames.size();
    QVERIFY(canvas.centerAt(40000, 0));
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::ScrollRequired);
    QVERIFY(canvas.revealFocus(focus, false));
    QCOMPARE(canvas.focusVisibility(focus), HistoryFocusVisibility::Visible);
    QTRY_VERIFY(frames.size() > beforeRevealFrame);
    QCOMPARE(fixture.runtime().documentVersion(), beforeReveal);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel),
             modelBeforeReveal);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(canvas.centerAt(1920, 0.5));
    const auto newPosition = fixture.point(2400, 1);
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, newPosition);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, newPosition);
    QCOMPARE(destination->clips().count(), 1);
    const auto *created = dynamic_cast<SingingClip *>(*destination->clips().begin());
    QVERIFY(created);
    QCOMPARE(created->start(), 2400);
    QCOMPARE(created->notes().count(), 0);
    historyManager->undo();
    QCOMPARE(destination->clips().count(), 0);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());

    auto *editor = qobject_cast<TrackEditorView *>(fixture.host.get());
    QVERIFY(editor);
    QVERIFY(editor->setViewScale(2, 4));
    QVERIFY(editor->centerAt(1920, 0.5));
    const auto viewport = editor->viewState();
    const auto beforeFallback = fixture.runtime().documentVersion();
    const auto sourceContent = [&] {
        return TestSupport::projectSnapshot(*fixture.application.context->m_appModel)
            .value("content")
            .toObject()
            .value("tracks")
            .toArray()
            .at(0);
    };
    const auto sourceTrack = sourceContent();
    QSignalSpy failures(&canvas, &EditorRhiWidget::backendFailed);
    const auto reason = QStringLiteral("graphics context unavailable");
    QTest::ignoreMessage(QtCriticalMsg, "[TracksRhi] graphics context unavailable");
    canvas.sceneGraphError(QQuickWindow::ContextNotAvailable, reason);
    canvas.sceneGraphError(QQuickWindow::ContextNotAvailable, reason);
    QCOMPARE(failures.size(), 0);
    QTRY_VERIFY(fixture.canvas.isNull());
    QCOMPARE(failures.size(), 1);
    QCOMPARE(failures.first().first().toString(), reason);
    auto *legacy = editor->findChild<TracksGraphicsView *>();
    auto *list = editor->findChild<TrackListView *>();
    QVERIFY(legacy && list);
    QTRY_VERIFY(legacy->isVisible());
    QTRY_COMPARE(editor->viewState().horizontalScale, viewport.horizontalScale);
    QCOMPARE(editor->viewState().verticalScale, viewport.verticalScale);
    auto *scroll = list->verticalScrollBar();
    QTRY_VERIFY(scroll->maximum() > scroll->minimum());
    const auto initialScroll = scroll->value();
    QTest::keyClick(scroll, Qt::Key_Down);
    QTRY_VERIFY(scroll->value() > initialScroll);
    QCOMPARE(legacy->verticalScrollBar()->value(), scroll->value());
    QCOMPARE(fixture.runtime().documentVersion(), beforeFallback);
    QCOMPARE(sourceContent(), sourceTrack);
    QVERIFY(editor->setViewScale(2, 1));
    QVERIFY(editor->centerAt(1920, 0.5));
    QCoreApplication::processEvents();
    const auto legacyPosition = legacy->mapFromScene(QPointF(
        legacy->sceneXForTick(2400), 1.5 * TracksEditorGlobal::trackHeight * legacy->scaleY()));
    QVERIFY(legacy->viewport()->rect().contains(legacyPosition));
    QTest::mouseDClick(legacy->viewport(), Qt::LeftButton, Qt::NoModifier, legacyPosition);
    QTest::mouseRelease(legacy->viewport(), Qt::LeftButton, Qt::NoModifier, legacyPosition);
    QCOMPARE(destination->clips().count(), 1);
    QCOMPARE((*destination->clips().begin())->start(), 2400);
    QCOMPARE(sourceContent(), sourceTrack);
    historyManager->undo();
    QCOMPARE(destination->clips().count(), 0);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::rhiTrackFileDropImportsAtTheChosenSlot_data() {
    QTest::addColumn<bool>("append");
    QTest::addColumn<bool>("belowContent");
    QTest::newRow("existing-track") << false << false;
    QTest::newRow("append-track") << true << false;
    // The empty area below the append row belongs to it.
    QTest::newRow("below-the-append-slot") << true << true;
}

void NativeDesktopTests::rhiTrackFileDropImportsAtTheChosenSlot() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    QFETCH(bool, append);
    QFETCH(bool, belowContent);
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    const auto path = fixture.application.directory.filePath(QStringLiteral("drop.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.125f)));
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(fixture.host->isActiveWindow());
    auto *list = fixture.host->findChild<TrackListView *>();
    QVERIFY(list);
    QCOMPARE(list->trackCount(), 2);
    auto *model = fixture.application.context->m_appModel;
    const auto tracksBefore = model->tracks();
    const auto before = fixture.runtime().documentVersion();
    const auto position = fixture.point(960, append ? (belowContent ? 3 : 2) : 1);
    QVERIFY(canvas.rect().contains(position));
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(path)});
    QDragEnterEvent preview(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&canvas, &preview);
    QVERIFY(preview.isAccepted());
    const auto previewFrame = frames.size();
    QTRY_VERIFY(frames.size() > previewFrame);
    QCOMPARE(model->tracks(), tracksBefore);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QDragLeaveEvent leave;
    QApplication::sendEvent(&canvas, &leave);
    QVERIFY(leave.isAccepted());
    QVERIFY(!historyManager->canUndo());
    QDragEnterEvent enter(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&canvas, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&canvas, &move);
    QVERIFY(move.isAccepted());
    QDropEvent drop(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&canvas, &drop);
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

void NativeDesktopTests::rhiTrackClipDropOnAppendRowCreatesTrack() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(fixture.host->isActiveWindow());
    auto *model = fixture.application.context->m_appModel;
    QCOMPARE(model->tracks().size(), 2);
    auto *source = model->tracks().first();

    const auto before = fixture.runtime().documentVersion();
    const auto modelBefore = TestSupport::projectSnapshot(*model);
    // Two real tracks, so row 2 is the virtual append row.
    const auto press = fixture.point(960, 0);
    const auto release = fixture.point(960, 2);
    QVERIFY(canvas.rect().contains(press));
    QVERIFY(canvas.rect().contains(release));
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, press);
    const auto cancelOnFailure = qScopeGuard([&] {
        if (editSessionManager->hasActiveTransaction()) {
            QTest::keyClick(&canvas, Qt::Key_Escape);
            QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, release);
        }
    });
    moveWithButton(canvas, release);
    QVERIFY(editSessionManager->hasActiveTransaction());
    // The track only exists after the release: the drag itself writes nothing.
    QCOMPARE(model->tracks().size(), 2);
    QCOMPARE(TestSupport::projectSnapshot(*model), modelBefore);
    const auto previewFrame = frames.size();
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(!editSessionManager->hasActiveTransaction());

    QCOMPARE(model->tracks().size(), 3);
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    QCOMPARE(fixture.trackOfClip(), 2);
    auto *created = model->tracks().last();
    QVERIFY(created != source);
    QCOMPARE(created->name(), TrackController::tr("New Track"));
    QCOMPARE(created->clips().count(), 1);
    QCOMPARE(source->clips().count(), 0);
    QTRY_VERIFY(frames.size() > previewFrame || !failed.isEmpty());
    QVERIFY(failed.isEmpty());

    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(model->tracks().size(), 2);
    QCOMPARE(fixture.trackOfClip(), 0);
    QCOMPARE(TestSupport::projectSnapshot(*model), modelBefore);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::rhiAppendRowDoubleClickCreatesTrack() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(fixture.host->isActiveWindow());
    auto *model = fixture.application.context->m_appModel;
    QCOMPARE(model->tracks().size(), 2);
    const auto before = fixture.runtime().documentVersion();
    const auto appendRow = fixture.point(960, 2);
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, appendRow);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, appendRow);
    QCOMPARE(model->tracks().size(), 3);
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    QCOMPARE(model->tracks().last()->name(), TrackController::tr("New Track"));
    QVERIFY(failed.isEmpty());
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(model->tracks().size(), 2);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::rhiFileDropScrollsUntilTheDragLeaves() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    TestSupport::placeWindowOnScreen(*fixture.host, {1200, 500});
    QTRY_VERIFY(fixture.host->isActiveWindow());
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    QVERIFY(canvas.setViewScale(2, 4));
    QVERIFY(canvas.centerAt(1920, 1));
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    const auto path = fixture.application.directory.filePath(QStringLiteral("scroll-drop.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.125f)));
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(path)});
    const auto start = fixture.point(960, 1);
    const auto edge = QPoint(start.x(), canvas.height() - 2);
    QVERIFY(canvas.rect().contains(start));
    auto *window = fixture.host->windowHandle();
    QVERIFY(window);
    const auto oldCursor = QCursor::pos();
    const auto release = qScopeGuard([&] {
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier,
                            window->mapFromGlobal(canvas.mapToGlobal(edge)));
        QCursor::setPos(oldCursor);
    });
    QCursor::setPos(canvas.mapToGlobal(edge));
    QCoreApplication::processEvents();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier,
                      window->mapFromGlobal(canvas.mapToGlobal(start)));
    QVERIFY(QGuiApplication::mouseButtons().testFlag(Qt::LeftButton));
    const auto model = TestSupport::projectSnapshot(*fixture.application.context->m_appModel);
    const auto before = fixture.runtime().documentVersion();
    QDragEnterEvent enter(start, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&canvas, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(edge, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&canvas, &move);
    QVERIFY(move.isAccepted());
    const auto initialOffset = canvas.logicalVisibleRect().top();
    QTRY_VERIFY_WITH_TIMEOUT(canvas.logicalVisibleRect().top() > initialOffset + 4, 3000);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.application.context->m_appModel), model);
    QDragLeaveEvent leave;
    QApplication::sendEvent(&canvas, &leave);
    QVERIFY(leave.isAccepted());
    const auto stoppedOffset = canvas.logicalVisibleRect().top();
    QTest::qWait(80);
    QCOMPARE(canvas.logicalVisibleRect().top(), stoppedOffset);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::rhiAudioClipTrimAndMovePreserveTimeAnchors() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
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
    connect(&canvas, &EditorRhiWidget::backendFailed, &canvas,
            [&](const QString &reason) { backendError = reason; });
    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty() || !backendError.isEmpty());
    QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
    QTRY_VERIFY(canvas.isActiveWindow());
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
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(1200, 0));
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(720, 0));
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
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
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
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::AltModifier, press);
    moveWithButton(canvas, release, Qt::AltModifier);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(audio->trimStartMs(), 0.0);
    QCOMPARE(audio->playLengthMs(), 1000.0);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, release);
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
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, moveFrom);
    moveWithButton(canvas, moveTo);
    const auto beforeMoveFrame = frames.size();
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, moveTo);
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
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});
    QVERIFY(failed.isEmpty());
}

void NativeDesktopTests::rhiClipGroupDragCommitsAtomically_data() {
    QTest::addColumn<bool>("useTouch");
    QTest::newRow("mouse") << false;
    QTest::newRow("touch") << true;
}

void NativeDesktopTests::rhiClipGroupDragCommitsAtomically() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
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

    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(canvas.isActiveWindow());
    QVERIFY(failed.isEmpty());
    const auto before = fixture.runtime().documentVersion();
    const auto originalFirstStart = firstClip->start() + firstClip->clipStart();
    const auto originalSecondStart = secondClip->start() + secondClip->clipStart();

    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(&canvas, device, false);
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
            QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, point);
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
            QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, point);
        }
    };

    const auto firstPoint = fixture.point(960, 0);
    // The peer spans [960, 1920], so its centre is the only safe place to grab the body: both
    // edges belong to the resize handles.
    const auto secondPoint = fixture.point(1440, 1);
    const auto target = fixture.point(1920, 2);
    QVERIFY(canvas.rect().contains(firstPoint));
    QVERIFY(canvas.rect().contains(secondPoint));
    QVERIFY(canvas.rect().contains(target));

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
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, firstPoint);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ControlModifier, secondPoint);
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
    QVERIFY(editSessionManager->hasActiveTransaction());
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

void NativeDesktopTests::rhiClipGroupTrimAndNudgeCommitAtomically() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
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

    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(canvas.isActiveWindow());
    QVERIFY(failed.isEmpty());
    const auto before = fixture.runtime().documentVersion();

    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ControlModifier, fixture.point(2400, 1));
    QCOMPARE(appStatus->selectedClips.get().size(), 2);

    // Drag the right edge of the peer: the whole block is trimmed by the same delta. The peer
    // spans [1920, 2880], so its right edge is the only handle to grab here.
    const auto rightEdge = fixture.point(1920 + 960, 1);
    const auto edge = rightEdge - QPoint(1, 0);
    const auto target = fixture.point(1920 + 960 + 240, 1);
    QVERIFY(canvas.rect().contains(edge));
    QVERIFY(canvas.rect().contains(target));
    const auto previewFrame = frames.size();
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, edge);
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    moveWithButton(canvas, target, Qt::AltModifier);
    QTRY_VERIFY(frames.size() > previewFrame);
    QCOMPARE(secondClip->clipLen(), originalSecondLen);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, target);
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
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ControlModifier, fixture.point(2400, 1));
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    const auto originalFirstStart = firstClip->start() + firstClip->clipStart();
    const auto originalSecondStart = secondClip->start() + secondClip->clipStart();
    const auto step = canvas.snapStep(originalFirstStart);
    QVERIFY(step > 1);
    canvas.setFocus();
    const auto beforeNudge = fixture.runtime().documentVersion();
    QTest::keyClick(&canvas, Qt::Key_Right);
    QCOMPARE(fixture.runtime().documentVersion().revision, beforeNudge.revision + 1);
    QCOMPARE(firstClip->start() + firstClip->clipStart(), originalFirstStart + step);
    QCOMPARE(secondClip->start() + secondClip->clipStart(), originalSecondStart + step);
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(firstClip->start() + firstClip->clipStart(), originalFirstStart);
    QCOMPARE(secondClip->start() + secondClip->clipStart(), originalSecondStart);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::rhiClipRangeAnchorClearsWithTheSelection() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    Automation::ClipDraftDto secondDraft;
    secondDraft.properties.name = QStringLiteral("Anchor peer");
    secondDraft.properties.start = 2400;
    secondDraft.properties.length = 1920;
    secondDraft.properties.clipLen = 960;
    QVERIFY(fixture.runtime().project().insertClips(
        fixture.command(), {
                               {Automation::TrackId(fixture.firstTrackId), secondDraft}
    }));
    auto &model = *fixture.application.context->m_appModel;
    QList<Clip *> trackClips;
    for (auto *clip : model.tracks().at(0)->clips())
        trackClips.append(clip);
    QCOMPARE(trackClips.size(), 2);
    Clip *secondClip = nullptr;
    for (auto *clip : trackClips) {
        if (clip->id() != fixture.clipId)
            secondClip = clip;
    }
    QVERIFY(secondClip);
    const auto secondClipId = secondClip->id();
    historyManager->reset();

    QSignalSpy frames(&canvas, &EditorRhiWidget::frameSubmitted);
    QSignalSpy failed(&canvas, &EditorRhiWidget::backendFailed);
    canvas.requestFrame();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(canvas.isActiveWindow());
    QVERIFY(failed.isEmpty());
    const auto before = fixture.runtime().documentVersion();

    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, fixture.point(960, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{fixture.clipId});

    // Clicking the empty lane clears the selection, and the range anchor has to go with it.
    const auto blank = fixture.point(480, 1);
    QVERIFY(canvas.rect().contains(blank));
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, blank);
    QVERIFY(appStatus->selectedClips.get().isEmpty());

    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ShiftModifier, fixture.point(2400 + 480, 0));
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{secondClipId});

    // A right press keeps the group whatever modifiers come with it: the menu decides what to act
    // on, so Ctrl must not toggle the clip away.
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ControlModifier, fixture.point(960, 0));
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    for (const auto modifier : {Qt::ControlModifier, Qt::ShiftModifier}) {
        QTest::mouseClick(&canvas, Qt::RightButton, modifier, fixture.point(960, 0));
        QCOMPARE(appStatus->selectedClips.get().size(), 2);
        QVERIFY(appStatus->selectedClips.get().contains(fixture.clipId));
        QVERIFY(appStatus->selectedClips.get().contains(secondClipId));
    }
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::rhiTrackClipTitleRenamesInline() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    const auto editor = [&] {
        return canvas.rootObject()->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
    };
    QVERIFY(QTest::qWaitForWindowActive(fixture.host.get()));

    auto *clip = fixture.clip();
    QVERIFY(clip);
    const auto originalName = clip->name();
    const auto before = fixture.runtime().documentVersion();
    // The title band sits at the top of the clip row, not at its centre.
    const auto titleBandPoint = [&] {
        auto point = fixture.point(960, 0);
        point.setY(point.y() - qRound(TracksEditorGlobal::trackHeight * canvas.scaleY() * 0.5) +
                   qRound(EditorItemGeometry::clipTitleHeight * 0.5));
        return point;
    };

    // The clip body keeps opening the clip editor: no rename opens there.
    const auto bodyPoint = fixture.point(960, 0);
    QVERIFY(canvas.rect().contains(bodyPoint));
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, bodyPoint);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, bodyPoint);
    auto *overlay = editor();
    QVERIFY(!overlay || !overlay->isVisible());
    QCOMPARE(fixture.clip()->name(), originalName);
    QCOMPARE(fixture.runtime().documentVersion(), before);

    // Double clicking the band opens the editor anchored to it.
    QVERIFY(canvas.rect().contains(titleBandPoint()));
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTRY_VERIFY(editor() && editor()->hasActiveFocus());
    QCOMPARE(editor()->property("text").toString(), originalName);
    QCOMPARE(editor()->property("selectedText").toString(), originalName);
    overlay = editor();
    QVERIFY(overlay && overlay->isVisible());
    // A band anchor is one title high; the clip body would have been far taller.
    QVERIFY(QRectF(overlay->position(), overlay->size()).height() >= EditorItemGeometry::clipTitleHeight / 2);
    QVERIFY(QRectF(overlay->position(), overlay->size()).height() <=
            qRound(EditorItemGeometry::clipTitleHeight) + 4);
    QVERIFY(qAbs(QRectF(overlay->position(), overlay->size()).center().y() - titleBandPoint().y()) <= 3);
    // The width hugs the name instead of covering the whole band.
    QVERIFY(QRectF(overlay->position(), overlay->size()).width() >= ClipTitleInlineEdit::minimumEditorWidth);
    QVERIFY(QRectF(overlay->position(), overlay->size()).width() <= ClipTitleInlineEdit::maximumEditorWidth);

    // Esc drops the text and leaves no action behind.
    QTest::keyClicks(&canvas, QStringLiteral("Discarded"));
    QTest::keyClick(&canvas, Qt::Key_Escape);
    QTRY_VERIFY(!overlay->isVisible());
    QCOMPARE(fixture.clip()->name(), originalName);
    QCOMPARE(fixture.runtime().documentVersion(), before);

    // A pure host resize keeps the session alive: Windows resizes the foreground
    // window to make room for the touch keyboard, and that must not close the
    // rename before anything can be typed.
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTRY_VERIFY(editor() && editor()->hasActiveFocus());
    const auto hostSize = fixture.host->size();
    fixture.host->resize(hostSize.width(), hostSize.height() - 60);
    QCoreApplication::processEvents();
    QVERIFY(overlay->isVisible());
    QTest::keyClicks(&canvas, QStringLiteral("Resized phrase"));
    QTest::keyClick(&canvas, Qt::Key_Return);
    QTRY_COMPARE(fixture.clip()->name(), QStringLiteral("Resized phrase"));
    historyManager->undo();
    QTRY_COMPARE(fixture.clip()->name(), originalName);
    fixture.host->resize(hostSize);
    QCoreApplication::processEvents();

    // Enter commits exactly one undoable rename.
    const auto beforeEnter = fixture.runtime().documentVersion();
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTRY_VERIFY(editor() && editor()->hasActiveFocus());
    QTest::keyClicks(&canvas, QStringLiteral("Renamed phrase"));
    QTest::keyClick(&canvas, Qt::Key_Return);
    QTRY_COMPARE(fixture.clip()->name(), QStringLiteral("Renamed phrase"));
    QCOMPARE(fixture.runtime().documentVersion().revision, beforeEnter.revision + 1);
    QTRY_VERIFY(!overlay->isVisible());
    QVERIFY(historyManager->canUndo());
    historyManager->undo();
    QTRY_COMPARE(fixture.clip()->name(), originalName);

    // Zooming is an external event: the open edit commits instead of drifting.
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTRY_VERIFY(editor() && editor()->hasActiveFocus());
    QTest::keyClicks(&canvas, QStringLiteral("Zoomed phrase"));
    QVERIFY(canvas.setViewScale(2.5, 1.0));
    QTRY_COMPARE(fixture.clip()->name(), QStringLiteral("Zoomed phrase"));
    QTRY_VERIFY(!overlay->isVisible());
    historyManager->undo();
    QTRY_COMPARE(fixture.clip()->name(), originalName);
    QVERIFY(canvas.setViewScale(2.0, 1.0));
    QVERIFY(canvas.centerAt(1920, 0.5));
    QCoreApplication::processEvents();

    // Vertically shrunk far enough, the title is centred over the body and the
    // band no longer claims any double click.
    QVERIFY(canvas.setViewScale(2.0, 0.6));
    QCoreApplication::processEvents();
    const auto shortClipPoint = [&] {
        auto point = fixture.point(960, 0);
        point.setY(point.y() - qRound(TracksEditorGlobal::trackHeight * canvas.scaleY() * 0.5) +
                   qRound(EditorItemGeometry::clipTitleHeight * 0.5));
        return point;
    }();
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, shortClipPoint);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, shortClipPoint);
    QVERIFY(!overlay->isVisible());
    QVERIFY(canvas.setViewScale(2.0, 1.0));
    QVERIFY(canvas.centerAt(1920, 0.5));
    QCoreApplication::processEvents();

    // Deleting the target under an open editor closes it without writing.
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTRY_VERIFY(editor() && editor()->hasActiveFocus());
    QTest::keyClicks(&canvas, QStringLiteral("Removed phrase"));
    trackController->onRemoveClips({fixture.clipId});
    QTRY_VERIFY(!overlay->isVisible());
    QVERIFY(!fixture.application.context->m_appModel->findClipById(fixture.clipId));
}

void NativeDesktopTests::rhiTrackClipTitleSurvivesDocumentReplacement() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("RHI widgets require a native window backend");
    TrackFixture fixture;
    QVERIFY2(fixture.initialize({}, true), qPrintable(fixture.application.error));
    auto &canvas = *fixture.canvas;
    const auto editor = [&] {
        return canvas.rootObject()->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
    };
    QVERIFY(QTest::qWaitForWindowActive(fixture.host.get()));

    const auto titleBandPoint = [&] {
        auto point = fixture.point(960, 0);
        point.setY(point.y() - qRound(TracksEditorGlobal::trackHeight * canvas.scaleY() * 0.5) +
                   qRound(EditorItemGeometry::clipTitleHeight * 0.5));
        return point;
    };

    // Input can arrive at the new scale before the next frame.
    QVERIFY(canvas.setViewScale(4.0, 1.0));
    QVERIFY(canvas.centerAt(960, 0.5));
    QVERIFY(canvas.rect().contains(titleBandPoint()));
    QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, titleBandPoint());
    QTRY_VERIFY(editor() && editor()->hasActiveFocus());
    auto *overlay = editor();
    QVERIFY(overlay && overlay->isVisible());
    QTest::keyClicks(&canvas, QStringLiteral("Stale phrase"));

    const auto staleClipId = fixture.clipId;
    auto replacement = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::TrackDraftDto replacementTrack;
    Automation::ClipDraftDto replacementClip;
    replacementClip.type = Automation::ClipDraftDto::Type::Singing;
    replacementClip.properties.name = QStringLiteral("Replacement");
    replacementClip.properties.start = 0;
    replacementClip.properties.length = 480;
    replacementClip.properties.clipLen = 480;
    replacementTrack.clips.append(replacementClip);
    replacement.tracks = {replacementTrack};
    // The RHI canvas reacts to modelChanged before the editor view does, and its
    // viewport update unconditionally emits viewportChanged, so the session is
    // asked to submit while the new document is already installed.
    QVERIFY(fixture.runtime().documents().commitNewDocument(fixture.command(), replacement));

    QTRY_VERIFY(!overlay->isVisible());
    const auto *tracks = fixture.application.context->m_appModel->tracks().first();
    QVERIFY(tracks && tracks->clips().count() > 0);
    const auto *replacementModelClip = *tracks->clips().begin();
    // Ids come from a process-wide monotonic generator that a document swap
    // never resets, so the old id cannot resolve a clip of the new generation.
    // Should that invariant ever change, this assertion is the tripwire: the
    // stale write would then need the session to reject a different clip
    // object, not just a missing id.
    QVERIFY(replacementModelClip->id() != staleClipId);
    QCOMPARE(replacementModelClip->name(), QStringLiteral("Replacement"));
}
