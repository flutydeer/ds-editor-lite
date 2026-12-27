#include "tst_application_gui.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "TestSupport/WaveFixture.h"
#include "TestSupport/PointerInput.h"
#include "Global/TracksEditorGlobal.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/EditorContextMenus.h"
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace {

    QList<int> canonicalClipIds(const QList<int> &ids) {
        auto result = ids;
        std::sort(result.begin(), result.end());
        return result;
    }

    void appendEmptyTrack(Automation::CoreRuntime &runtime,
                          const Automation::CommandContext &context, const QString &name) {
        Automation::TrackDraftDto draft;
        draft.name = name;
        runtime.project().insertTrack(context, appModel->tracks().size(), draft);
    }

}

void ApplicationGuiTests::trackCtrlDragDuplicatesTheSelection() {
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

    Automation::TrackDraftDto sourceTrack;
    sourceTrack.name = QStringLiteral("Copy source");
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.name = QStringLiteral("Copy A");
    clipDraft.properties.start = 960;
    clipDraft.properties.length = 1920;
    clipDraft.properties.clipLen = 1920;
    sourceTrack.clips.append(clipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, sourceTrack));
    appendEmptyTrack(runtime, commandContext(), QStringLiteral("Copy target"));

    auto *sourceTrackModel = appModel->tracks().at(0);
    auto *targetTrackModel = appModel->tracks().at(1);
    auto *clip = *sourceTrackModel->clips().begin();
    QVERIFY(clip);
    const auto clipId = clip->id();

    editor.resize(1200, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2.0, 0.575));
    TestSupport::setTrackStart(canvas, 0);
    canvas->setVerticalOffset(0);
    QCoreApplication::processEvents();
    auto item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);

    constexpr int moveTicks = 480;
    const auto rowHeight = TracksEditorGlobal::trackHeight * canvas->scaleY();
    const auto tickDelta = TestSupport::trackSceneX(canvas, moveTicks) - TestSupport::trackSceneX(canvas, 0);
    const auto from = TestSupport::trackScenePoint(canvas, item->sceneBounds().center());
    const auto to =
        TestSupport::trackScenePoint(canvas, item->sceneBounds().center() + QPointF(tickDelta, rowHeight));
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
    const auto originalStart = clip->start();

    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({clipId}));
    // A Ctrl click that never moves deselects on release, not on press.
    TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::ControlModifier, from);
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({clipId}));
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::ControlModifier, from);
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), before);

    // Ctrl held before the press copies as well, the way the other DAWs do it.
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, from);
    TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::ControlModifier, from);
    QMouseEvent copyMove(QEvent::MouseMove, QPointF(to),
                         QPointF(canvas->mapToGlobal(to)), Qt::NoButton,
                         Qt::LeftButton, Qt::ControlModifier);
    QApplication::sendEvent(canvas, &copyMove);
    // The source keeps its place: only the copy preview follows the pointer.
    QCOMPARE(clip->start(), originalStart);
    QCOMPARE(item->start(), originalStart);
    QCOMPARE(item->trackIndex(), 0);
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), before);

    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::ControlModifier, to);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(runtime.documentVersion().revision, version.revision + 1);
    QCOMPARE(clip->start(), originalStart);
    QCOMPARE(sourceTrackModel->clips().count(), 1);
    QCOMPARE(*sourceTrackModel->clips().begin(), clip);
    QCOMPARE(targetTrackModel->clips().count(), 1);
    auto *copy = *targetTrackModel->clips().begin();
    QVERIFY(copy && copy->id() != clipId);
    QCOMPARE(copy->start(), originalStart + moveTicks);
    // The copies replace the selection, so the next gesture grabs them.
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({copy->id()}));
    QCOMPARE(appStatus->activeClipId.get(), copy->id());
    const auto copyId = copy->id();

    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*appModel), before);
    QCOMPARE(targetTrackModel->clips().count(), 0);
    QVERIFY(!appModel->findClipById(copyId));
    QVERIFY(appModel->findClipById(clipId));

    // Ctrl arriving mid-drag reaches the preview without any pointer event.
    const auto afterUndo = runtime.documentVersion();
    TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QMouseEvent move(QEvent::MouseMove, QPointF(to), QPointF(canvas->mapToGlobal(to)),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &move);
    QCOMPARE(item->start(), originalStart + moveTicks);
    QCOMPARE(item->trackIndex(), 1);
    QTest::keyPress(canvas->window(), Qt::Key_Control);
    QCOMPARE(item->start(), originalStart);
    QCOMPARE(item->trackIndex(), 0);
    QCOMPARE(clip->start(), originalStart);
    QCOMPARE(runtime.documentVersion(), afterUndo);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), before);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::ControlModifier, to);
    QTest::keyRelease(canvas->window(), Qt::Key_Control);
    QCOMPARE(targetTrackModel->clips().count(), 1);
    copy = *targetTrackModel->clips().begin();
    QVERIFY(copy && copy->id() != clipId);
    QCOMPARE(copy->start(), originalStart + moveTicks);
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({copy->id()}));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*appModel), before);
}

void ApplicationGuiTests::trackClipGroupDragCommitsAtomically_data() {
    QTest::addColumn<bool>("audioAnchor");
    QTest::newRow("singing-block") << false;
    QTest::newRow("audio-anchor") << true;
}

void ApplicationGuiTests::trackClipGroupDragCommitsAtomically() {
    QFETCH(bool, audioAnchor);
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    const auto clearDocument = qScopeGuard([&] {
        trackController->setPresentationWindow(nullptr);
        TestSupport::cancelTrackGesture(canvas);
        runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
        const auto finished = QTest::qWaitFor([] { return taskManager->tasks().isEmpty(); }, 10000);
        QTest::qVerify(finished, "audio tasks finished", "release the clip block fixture", __FILE__,
                       __LINE__);
    });

    Automation::TrackDraftDto firstTrack;
    firstTrack.name = QStringLiteral("Block source");
    Automation::ClipDraftDto firstClipDraft;
    firstClipDraft.type = Automation::ClipDraftDto::Type::Singing;
    firstClipDraft.properties.name = QStringLiteral("Block A");
    firstClipDraft.properties.start = 480;
    firstClipDraft.properties.length = 1920;
    firstClipDraft.properties.clipLen = 1920;
    firstTrack.clips.append(firstClipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, firstTrack));

    Automation::TrackDraftDto secondTrack;
    secondTrack.name = QStringLiteral("Block anchor");
    Automation::ClipDraftDto anchorDraft;
    anchorDraft.properties.name = QStringLiteral("Block B");
    anchorDraft.properties.start = 960;
    anchorDraft.properties.length = 1920;
    anchorDraft.properties.clipLen = 1920;
    if (audioAnchor) {
        anchorDraft.type = Automation::ClipDraftDto::Type::Audio;
        anchorDraft.audioPath = directory.filePath(QStringLiteral("block.wav"));
        QVERIFY(
            TestSupport::writeWave(anchorDraft.audioPath, QVector<float>(40000, 0.1f), 1, 8000));
        anchorDraft.hasRealTimeAnchor = true;
        anchorDraft.properties.start = 0;
        anchorDraft.properties.clipStart = 960;
        anchorDraft.properties.length = 3840;
        anchorDraft.properties.trimStartMs = 500;
        anchorDraft.properties.playLengthMs = 2000;
        anchorDraft.properties.materialLengthMs = 5000;
    } else {
        anchorDraft.type = Automation::ClipDraftDto::Type::Singing;
    }
    secondTrack.clips.append(anchorDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 1, secondTrack));
    appendEmptyTrack(runtime, commandContext(), QStringLiteral("Block target"));
    QCOMPARE(appModel->tracks().size(), 3);

    auto *blockClip = *appModel->tracks().at(0)->clips().begin();
    auto *anchorClip = *appModel->tracks().at(1)->clips().begin();
    QVERIFY(blockClip && anchorClip);
    const auto blockClipId = blockClip->id();
    const auto anchorClipId = anchorClip->id();
    if (audioAnchor) {
        const auto *audio = qobject_cast<const AudioClip *>(anchorClip);
        QVERIFY(audio && audio->hasRealTimeAnchor());
        QTRY_VERIFY(audio->audioInfo().frames > 0);
        QTRY_VERIFY(taskManager->tasks().isEmpty());
    }

    editor.resize(1200, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto originalBlockStart = blockClip->start() + blockClip->clipStart();
    const auto originalAnchorStart = anchorClip->start() + anchorClip->clipStart();
    constexpr int originalBlockTrack = 0;
    constexpr int originalAnchorTrack = 1;

    auto blockItem = TestSupport::trackClip(editor, blockClipId);
    auto anchorItem = TestSupport::trackClip(editor, anchorClipId);
    QVERIFY(blockItem && anchorItem);
    const auto pointFor = [canvas](const auto &item) {
        return TestSupport::trackScenePoint(canvas, item->sceneBounds().center());
    };
    QVERIFY(canvas->boundingRect().toRect().contains(pointFor(blockItem)));
    QVERIFY(canvas->boundingRect().toRect().contains(pointFor(anchorItem)));

    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, pointFor(blockItem));
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::ControlModifier,
                      pointFor(anchorItem));
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()),
             canonicalClipIds({blockClipId, anchorClipId}));

    constexpr int moveTicks = 480;
    const auto rowPitch = TracksEditorGlobal::trackHeight * canvas->scaleY();
    const auto tickDelta = TestSupport::trackSceneX(canvas, moveTicks) - TestSupport::trackSceneX(canvas, 0);
    const auto from = TestSupport::trackScenePoint(canvas, anchorItem->sceneBounds().center());
    const auto to = TestSupport::trackScenePoint(canvas, anchorItem->sceneBounds().center() +
                                         QPointF(tickDelta, rowPitch));
    QCOMPARE(canvas->clipIdAt(from), anchorItem->id);

    TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    // Pressing a clip that belongs to the block must keep the block, not collapse it.
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()),
             canonicalClipIds({blockClipId, anchorClipId}));
    QVERIFY(editSessionManager->hasActiveTransaction());
    {
        QMouseEvent move(QEvent::MouseMove, QPointF(to),
                         QPointF(canvas->mapToGlobal(to)), Qt::NoButton, Qt::LeftButton,
                         Qt::AltModifier);
        QApplication::sendEvent(canvas, &move);
    }
    QCOMPARE(blockItem->start() + blockItem->clipStart(), originalBlockStart + moveTicks);
    QCOMPARE(anchorItem->start() + anchorItem->clipStart(), originalAnchorStart + moveTicks);
    QCOMPARE(blockItem->trackIndex(), originalBlockTrack + 1);
    QCOMPARE(anchorItem->trackIndex(), originalAnchorTrack + 1);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::AltModifier, to);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(blockClip->start() + blockClip->clipStart(), originalBlockStart + moveTicks);
    QCOMPARE(anchorClip->start() + anchorClip->clipStart(), originalAnchorStart + moveTicks);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    if (audioAnchor) {
        const auto *audio = qobject_cast<const AudioClip *>(anchorClip);
        QVERIFY(audio);
        QCOMPARE(audio->trimStartMs(), 500.0);
        QCOMPARE(audio->playLengthMs(), 2000.0);
        QCOMPARE(audio->materialLengthMs(), 5000.0);
    }
    QVERIFY(historyManager->canUndo());
    blockItem = TestSupport::trackClip(editor, blockClipId);
    anchorItem = TestSupport::trackClip(editor, anchorClipId);
    QVERIFY(blockItem && anchorItem);
    QCOMPARE(blockItem->start(), blockClip->start());
    QCOMPARE(anchorItem->start(), anchorClip->start());
    QCOMPARE(blockItem->trackIndex(), originalBlockTrack + 1);
    QCOMPARE(anchorItem->trackIndex(), originalAnchorTrack + 1);

    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(blockClip->start() + blockClip->clipStart(), originalBlockStart);
    QCOMPARE(anchorClip->start() + anchorClip->clipStart(), originalAnchorStart);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(blockClip->start() + blockClip->clipStart(), originalBlockStart + moveTicks);
    QCOMPARE(anchorClip->start() + anchorClip->clipStart(), originalAnchorStart + moveTicks);
}

void ApplicationGuiTests::trackClipGroupTrimCommitsAtomically_data() {
    QTest::addColumn<int>("edge");
    QTest::newRow("right-edge") << 1;
    QTest::newRow("left-edge") << -1;
}

void ApplicationGuiTests::trackClipGroupTrimCommitsAtomically() {
    QFETCH(int, edge);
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

    Automation::TrackDraftDto firstTrack;
    firstTrack.name = QStringLiteral("Trim source");
    Automation::ClipDraftDto firstClipDraft;
    firstClipDraft.type = Automation::ClipDraftDto::Type::Singing;
    firstClipDraft.properties.start = 960;
    firstClipDraft.properties.length = 4800;
    firstClipDraft.properties.clipStart = 480;
    firstClipDraft.properties.clipLen = 1920;
    firstTrack.clips.append(firstClipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, firstTrack));

    Automation::TrackDraftDto secondTrack;
    secondTrack.name = QStringLiteral("Trim peer");
    Automation::ClipDraftDto secondClipDraft;
    secondClipDraft.type = Automation::ClipDraftDto::Type::Singing;
    secondClipDraft.properties.start = 1440;
    secondClipDraft.properties.length = 4800;
    secondClipDraft.properties.clipStart = 480;
    secondClipDraft.properties.clipLen = 1920;
    secondTrack.clips.append(secondClipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 1, secondTrack));

    auto *firstClip = *appModel->tracks().at(0)->clips().begin();
    auto *secondClip = *appModel->tracks().at(1)->clips().begin();
    QVERIFY(firstClip && secondClip);
    const auto firstClipId = firstClip->id();
    const auto secondClipId = secondClip->id();
    const auto originalFirstLen = firstClip->clipLen();
    const auto originalSecondLen = secondClip->clipLen();

    editor.resize(1200, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();

    auto firstItem = TestSupport::trackClip(editor, firstClipId);
    auto secondItem = TestSupport::trackClip(editor, secondClipId);
    QVERIFY(firstItem && secondItem);
    const auto pointFor = [canvas](const auto &item) {
        return TestSupport::trackScenePoint(canvas, item->sceneBounds().center());
    };
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, pointFor(firstItem));
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::ControlModifier,
                      pointFor(secondItem));
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()),
             canonicalClipIds({firstClipId, secondClipId}));

    constexpr int trimTicks = 240;
    const auto tickDelta = TestSupport::trackSceneX(canvas, trimTicks) - TestSupport::trackSceneX(canvas, 0);
    const auto edgeScene = QPointF(edge > 0 ? secondItem->sceneBounds().right() - 2
                                            : secondItem->sceneBounds().left() + 2,
                                   secondItem->sceneBounds().center().y());
    const auto from = TestSupport::trackScenePoint(canvas, edgeScene);
    const auto to = TestSupport::trackScenePoint(canvas, edgeScene + QPointF(edge * tickDelta, 0));
    QVERIFY(canvas->boundingRect().toRect().contains(from));

    TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    // The edge press must keep the block: trimming one clip trims the whole selection.
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()),
             canonicalClipIds({firstClipId, secondClipId}));
    {
        QMouseEvent move(QEvent::MouseMove, QPointF(to),
                         QPointF(canvas->mapToGlobal(to)), Qt::NoButton, Qt::LeftButton,
                         Qt::AltModifier);
        QApplication::sendEvent(canvas, &move);
    }
    QCOMPARE(secondItem->clipLen(), originalSecondLen + trimTicks);
    QCOMPARE(firstItem->clipLen(), originalFirstLen + trimTicks);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::AltModifier, to);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(firstClip->clipLen(), originalFirstLen + trimTicks);
    QCOMPARE(secondClip->clipLen(), originalSecondLen + trimTicks);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(historyManager->canUndo());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(firstClip->clipLen(), originalFirstLen);
    QCOMPARE(secondClip->clipLen(), originalSecondLen);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackClipSelectionModifiersAndNudge_data() {
    QTest::addColumn<bool>("rangeSelect");
    QTest::addColumn<int>("editorWidth");
    for (const auto width : {800, 1400}) {
        QTest::newRow(qPrintable(QStringLiteral("shift-range-%1").arg(width))) << true << width;
        QTest::newRow(qPrintable(QStringLiteral("ctrl-toggle-%1").arg(width))) << false << width;
    }
}

void ApplicationGuiTests::trackClipSelectionModifiersAndNudge() {
    QFETCH(bool, rangeSelect);
    QFETCH(int, editorWidth);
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

    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Nudge track");
    for (int index = 0; index < 3; ++index) {
        Automation::ClipDraftDto clipDraft;
        clipDraft.type = Automation::ClipDraftDto::Type::Singing;
        clipDraft.properties.name = QStringLiteral("Nudge %1").arg(index);
        clipDraft.properties.start = 480 + index * 1920;
        clipDraft.properties.length = 960;
        clipDraft.properties.clipLen = 960;
        trackDraft.clips.append(clipDraft);
    }
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    appendEmptyTrack(runtime, commandContext(), QStringLiteral("Nudge target"));
    QCOMPARE(appModel->tracks().size(), 2);

    QList<Clip *> clips;
    for (auto *clip : appModel->tracks().at(0)->clips())
        clips.append(clip);
    QCOMPARE(clips.size(), 3);
    const auto firstId = clips.at(0)->id();
    const auto lastId = clips.at(2)->id();

    editor.resize(editorWidth, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    // Native window systems may constrain the requested window size to the screen.
    // Fit the fixture's clips to the actual canvas instead of requiring a desktop width.
    constexpr int visibleTicks = 5760;
    constexpr int horizontalInsets = TracksEditorGlobal::trackViewLeftMargin + 20;
    QTRY_VERIFY(canvas->isVisible() && canvas->width() > horizontalInsets);
    const auto availableWidth = canvas->width() - horizontalInsets;
    const auto scale = availableWidth * static_cast<double>(AppGlobal::ticksPerQuarterNote) /
                       (visibleTicks * TracksEditorGlobal::pixelsPerQuarterNote);
    QVERIFY(canvas->setViewScale(std::min(1.5, scale), 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();

    auto firstItem = TestSupport::trackClip(editor, firstId);
    auto lastItem = TestSupport::trackClip(editor, lastId);
    QVERIFY(firstItem && lastItem);
    const auto pointFor = [canvas](const auto &item) {
        return TestSupport::trackScenePoint(canvas, item->sceneBounds().center());
    };
    QVERIFY(canvas->boundingRect().toRect().contains(pointFor(firstItem)));
    QVERIFY(canvas->boundingRect().toRect().contains(pointFor(lastItem)));
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, pointFor(firstItem));
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({firstId}));
    const auto modifier = rangeSelect ? Qt::ShiftModifier : Qt::ControlModifier;
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, modifier, pointFor(lastItem));
    const auto expectedSelection =
        rangeSelect ? QList<int>{firstId, clips.at(1)->id(), lastId} : QList<int>{firstId, lastId};
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds(expectedSelection));

    const auto visibleStartOf = [](const Clip *clip) { return clip->start() + clip->clipStart(); };
    const auto originalStarts = [&] {
        QList<int> starts;
        for (const auto clipId : expectedSelection)
            starts.append(visibleStartOf(appModel->findClipById(clipId)));
        return starts;
    }();

    // Arrow keys move the whole selection by one WYSIWYG grid step.
    canvas->forceActiveFocus();
    const auto step = canvas->snapStep(originalStarts.constFirst());
    QVERIFY(step > 1);
    auto baseline = runtime.documentVersion();
    QTest::keyClick(canvas->window(), Qt::Key_Right);
    QCOMPARE(runtime.documentVersion().revision, baseline.revision + 1);
    for (qsizetype index = 0; index < expectedSelection.size(); ++index) {
        QCOMPARE(visibleStartOf(appModel->findClipById(expectedSelection.at(index))),
                 originalStarts.at(index) + step);
    }
    QVERIFY(runtime.history().undo(commandContext()));
    for (qsizetype index = 0; index < expectedSelection.size(); ++index) {
        QCOMPARE(visibleStartOf(appModel->findClipById(expectedSelection.at(index))),
                 originalStarts.at(index));
    }

    // Arrow keys also move the block down one track.
    canvas->forceActiveFocus();
    baseline = runtime.documentVersion();
    QTest::keyClick(canvas->window(), Qt::Key_Down);
    QCOMPARE(runtime.documentVersion().revision, baseline.revision + 1);
    for (const auto clipId : expectedSelection) {
        Track *track = nullptr;
        QVERIFY(appModel->findClipById(clipId, track));
        QCOMPARE(static_cast<int>(appModel->tracks().indexOf(track)), 1);
    }
    QVERIFY(runtime.history().undo(commandContext()));
    for (const auto clipId : expectedSelection) {
        Track *track = nullptr;
        QVERIFY(appModel->findClipById(clipId, track));
        QCOMPARE(static_cast<int>(appModel->tracks().indexOf(track)), 0);
    }

    // A plain click on a clip that belongs to the selection collapses it to that clip.
    baseline = runtime.documentVersion();
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, pointFor(lastItem));
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({lastId}));
    QCOMPARE(runtime.documentVersion(), baseline);
}

void ApplicationGuiTests::trackClipRangeAnchorClearsWithTheSelection_data() {
    QTest::addColumn<int>("editorWidth");
    QTest::newRow("compact") << 800;
    QTest::newRow("wide") << 1400;
}

void ApplicationGuiTests::trackClipRangeAnchorClearsWithTheSelection() {
    QFETCH(int, editorWidth);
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

    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Anchor track");
    for (int index = 0; index < 3; ++index) {
        Automation::ClipDraftDto clipDraft;
        clipDraft.type = Automation::ClipDraftDto::Type::Singing;
        clipDraft.properties.name = QStringLiteral("Anchor %1").arg(index);
        clipDraft.properties.start = 480 + index * 1920;
        clipDraft.properties.length = 960;
        clipDraft.properties.clipLen = 960;
        trackDraft.clips.append(clipDraft);
    }
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    appendEmptyTrack(runtime, commandContext(), QStringLiteral("Anchor target"));

    QList<Clip *> clips;
    for (auto *clip : appModel->tracks().at(0)->clips())
        clips.append(clip);
    QCOMPARE(clips.size(), 3);
    const auto firstId = clips.at(0)->id();
    const auto lastId = clips.at(2)->id();

    editor.resize(editorWidth, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    // Native window systems may constrain the requested window size to the screen.
    // Fit the fixture's clips to the actual canvas instead of requiring a desktop width.
    constexpr int visibleTicks = 5760;
    constexpr int horizontalInsets = TracksEditorGlobal::trackViewLeftMargin + 20;
    QTRY_VERIFY(canvas->isVisible() && canvas->width() > horizontalInsets);
    const auto availableWidth = canvas->width() - horizontalInsets;
    const auto scale = availableWidth * static_cast<double>(AppGlobal::ticksPerQuarterNote) /
                       (visibleTicks * TracksEditorGlobal::pixelsPerQuarterNote);
    QVERIFY(canvas->setViewScale(std::min(1.5, scale), 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();

    auto firstItem = TestSupport::trackClip(editor, firstId);
    auto lastItem = TestSupport::trackClip(editor, lastId);
    QVERIFY(firstItem && lastItem);
    const auto pointFor = [canvas](const auto &item) {
        return TestSupport::trackScenePoint(canvas, item->sceneBounds().center());
    };
    QVERIFY(canvas->boundingRect().toRect().contains(pointFor(firstItem)));
    QVERIFY(canvas->boundingRect().toRect().contains(pointFor(lastItem)));
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, pointFor(firstItem));
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({firstId}));

    // Clicking the empty lane below the clips clears the selection. The range anchor has to go with
    // it, so a Shift click afterwards selects one clip instead of ranging from the old one.
    const auto blank = TestSupport::trackScenePoint(canvas,
        QPointF(TestSupport::trackSceneX(canvas, 480), TracksEditorGlobal::trackHeight * 1.5));
    QVERIFY(canvas->boundingRect().toRect().contains(blank));
    QCOMPARE(canvas->clipIdAt(blank), -1);
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, blank);
    QVERIFY(appStatus->selectedClips.get().isEmpty());

    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, pointFor(lastItem));
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({lastId}));

    // A right press keeps the group whatever modifiers come with it: the menu decides what to act
    // on, so Ctrl must not toggle the clip away and Shift must not rebuild the range.
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, pointFor(firstItem));
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()),
             canonicalClipIds({firstId, lastId}));
    auto secondItem = TestSupport::trackClip(editor, clips.at(1)->id());
    QVERIFY(secondItem);
    const auto rightClick = [&](QPoint point, Qt::KeyboardModifier modifier) {
        QSignalSpy requested(canvas, &TrackCanvasItem::contextMenuRequested);
        TestSupport::trackMouseClick(canvas, Qt::RightButton, modifier, point);
        // A platform-generated context menu can grab the next press before it is exposed.
        if (!requested.isEmpty()) {
            QTRY_VERIFY(TestSupport::editorContextMenu());
            TestSupport::dismissEditorContextMenu();
            QTRY_VERIFY(!TestSupport::editorContextMenu());
        }
        editor.requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), &editor);
    };
    for (const auto modifier : {Qt::ControlModifier, Qt::ShiftModifier}) {
        rightClick(pointFor(firstItem), modifier);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()),
                 canonicalClipIds({firstId, lastId}));
    }
    rightClick(pointFor(secondItem), Qt::ControlModifier);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(canonicalClipIds(appStatus->selectedClips.get()), canonicalClipIds({clips.at(1)->id()}));
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}
