#include "tst_application_gui.h"
#include "../TestSupport/QuickClipToolbar.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/MainWindowFixture.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Controller/ClipboardController.h"
#include "Controller/PlaybackController.h"
#include "Controller/TrackController.h"
#include "Global/ControllerGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/NoteLyricPresentation.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollContextMenuController.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "UI/Window/MainWindow.h"
#include "../TestSupport/PointerInput.h"

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QtTest/QTest>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QInputMethodEvent>
#include <QSignalSpy>
#include <QMimeData>
#include <QScopeGuard>
#include <QTextDocument>
#include <QQuickWindow>
#include <QAccessible>

#include <algorithm>

namespace {
    void moveNotePointer(QQuickWindow &window, const QPoint &point,
                         Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QMouseEvent move(QEvent::MouseMove, point, window.mapToGlobal(point), Qt::NoButton,
                         Qt::LeftButton, modifiers);
        QCoreApplication::sendEvent(&window, &move);
    }
}

void ApplicationGuiTests::createPianoRollProject() {
    auto &runtime = *context->m_coreRuntime;
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Mouse gesture");
    const auto insertedTrack = runtime.project().insertTrack(commandContext(), 0, track);
    QVERIFY(insertedTrack);
    QCOMPARE(insertedTrack.get().affectedObjects.size(), 1);
    trackId = Automation::TrackId(insertedTrack.get().affectedObjects.first().value);

    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Singing;
    clip.properties.name = QStringLiteral("Mouse gesture");
    clip.properties.length = 3840;
    clip.properties.clipLen = 3840;
    const auto insertedClip =
        runtime.project().insertClips(commandContext(), {
                                                            {.trackId = trackId, .clip = clip}
    });
    QVERIFY(insertedClip);
    QCOMPARE(insertedClip.get().affectedObjects.size(), 1);
    singingClip = dynamic_cast<SingingClip *>(
        context->m_appModel->findClipById(insertedClip.get().affectedObjects.first().value));
    QVERIFY(singingClip);
    clipController->setClip(singingClip);
    appStatus->activeClipId = singingClip->id();
    appStatus->pianoRollQuantize = 16;
    appStatus->pianoRollQuantizeEnabled = true;
    historyManager->reset();
}

void ApplicationGuiTests::openPianoRoll() {
    if (QTest::currentTestFailed())
        return;
    QVERIFY(singingClip);
    pianoWindow = std::make_unique<TestSupport::PianoRollWindow>();
    auto &editor = pianoWindow->view();
    editor.setDataContext(singingClip);
    TestSupport::showQuickEditorWindow(*pianoWindow, {900, 500});
    if (QTest::currentTestFailed())
        return;
    auto *canvas = pianoCanvas();
    QVERIFY(canvas);
    QTRY_VERIFY(canvas->isVisible() && canvas->width() > 700);
    QVERIFY(editor.setViewScale(1, 1));
    QVERIFY(editor.centerAt(singingClip->start() + 1920, 60));
    QVERIFY(editor.focusEditor());
    QTRY_VERIFY(canvas->hasActiveFocus());
}

PianoRollCanvasItem *ApplicationGuiTests::pianoCanvas() const {
    return TestSupport::pianoCanvas(pianoWindow->view());
}

QPoint ApplicationGuiTests::pointFor(double tick, double key) const {
    auto *canvas = pianoCanvas();
    return canvas->mapToScene(TestSupport::pianoPoint(*canvas, tick, key)).toPoint();
}

void ApplicationGuiTests::nativePianoRollCommitsNotesAndInlineLyrics() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    QQuickWindow window;
    window.resize(720, 390);
    QQuickItem dockSlot(window.contentItem());
    dockSlot.setPosition({37, 23});
    dockSlot.setSize({640, 340});
    QQuickWindow detached;
    detached.resize(720, 390);
    QQuickItem detachedSlot(detached.contentItem());
    detachedSlot.setPosition({29, 17});
    detachedSlot.setSize(dockSlot.size());
    PianoRollView editor;
    editor.setDataContext(singingClip);
    editor.onEditModeChanged(ClipEditorGlobal::DrawNote);
    auto *nativeCanvas = editor.findChild<PianoRollCanvasItem *>();
    QVERIFY(nativeCanvas);
    auto &canvas = *nativeCanvas;
    auto *const scene = editor.quickContent();
    editor.attachQuickPresentation(&dockSlot);
    QCOMPARE(scene->parentItem(), &dockSlot);
    QCOMPARE(canvas.window(), &window);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    const bool previousAccessibility = QAccessible::isActive();
    QAccessible::setActive(true);
    const auto restoreAccessibility = qScopeGuard([&] { QAccessible::setActive(previousAccessibility); });
    auto *canvasAccessible = QAccessible::queryAccessibleInterface(&canvas);
    QVERIFY(canvasAccessible);
    QCOMPARE(canvasAccessible->role(), QAccessible::Canvas);
    QVERIFY(canvasAccessible->text(QAccessible::Name).contains(singingClip->name()));
    const auto *windowAccessible = QAccessible::queryAccessibleInterface(&window);
    QVERIFY(windowAccessible && windowAccessible->indexOfChild(canvasAccessible) >= 0);
    QVERIFY(canvas.setViewScale(1, 1));
    QVERIFY(canvas.centerAt(1920, 60));
    const auto pointAt = [&](double tick, double key) {
        return canvas
            .mapToScene({(tick - canvas.startTick()) * canvas.width() /
                             (canvas.endTick() - canvas.startTick()),
                         canvas.height() / 2 + (canvas.centerKeyIndex() - key) *
                                                   ClipEditorGlobal::noteHeight * canvas.scaleY()})
            .toPoint();
    };
    const auto first = pointAt(510, 60);
    const auto last = pointAt(940, 60);
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    QTest::mousePress(&window, Qt::LeftButton, {}, first);
    QTest::mouseMove(&window, last);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QVERIFY(!appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QCOMPARE(singingClip->notes().count(), 0);
    QTest::mouseRelease(&window, Qt::LeftButton, {}, last);
    QTRY_COMPARE(singingClip->notes().count(), 1);
    const auto *note = *singingClip->notes().begin();
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    editor.onEditModeChanged(ClipEditorGlobal::Select);
    editor.attachQuickPresentation(&detachedSlot);
    QCOMPARE(editor.quickContent(), scene);
    QCOMPARE(scene->parentItem(), &detachedSlot);
    QCOMPARE(canvas.window(), &detached);
    detached.show();
    QVERIFY(QTest::qWaitForWindowExposed(&detached));
    detached.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &detached);
    const auto notePoint = pointAt(640, 60);
    QTest::mouseClick(&detached, Qt::LeftButton, {}, notePoint);
    QVERIFY(canvasAccessible->text(QAccessible::Description).contains(note->lyric()));
    QVERIFY(canvasAccessible->text(QAccessible::Description).contains(QStringLiteral("C4")));
    QContextMenuEvent menuEvent(QContextMenuEvent::Mouse, notePoint,
                                detached.mapToGlobal(notePoint));
    QApplication::sendEvent(&detached, &menuEvent);
    {
        const auto close = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        QCOMPARE(menu->window()->transientParent(), &detached);
        auto *language = TestSupport::editorContextAction(
            *menu, PianoRollContextMenuController::tr("Language"));
        QVERIFY(language && language->property("subMenu").value<QObject *>());
        TestSupport::dismissEditorContextMenu();
        QTRY_VERIFY(!TestSupport::editorContextMenu());
        QTRY_COMPARE(QGuiApplication::focusWindow(), &detached);
    }
    QTest::mouseDClick(&detached, Qt::LeftButton, {}, notePoint);
    auto *field = canvas.findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
    QVERIFY(field);
    QTRY_VERIFY(field->hasActiveFocus());
    const auto *accessible = QAccessible::queryAccessibleInterface(field);
    QVERIFY(accessible);
    QCOMPARE(accessible->text(QAccessible::Name), PianoRollCanvasItem::tr("Lyric"));
    const auto previous = note->lyric();
    QTest::keySequence(&detached, QKeySequence::SelectAll);
    QTest::keyClick(&detached, Qt::Key_A);
    QTest::keyClick(&detached, Qt::Key_Return);
    QTRY_COMPARE(note->lyric(), QStringLiteral("a"));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(note->lyric(), previous);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(singingClip->notes().count(), 0);
    editor.attachQuickPresentation(nullptr);
    QCOMPARE(scene->parentItem(), nullptr);
    QVERIFY(!canvas.window());
    editor.attachQuickPresentation(&dockSlot);
    QTRY_COMPARE(canvas.window(), &window);
    QTRY_VERIFY(canvas.isVisible());
}

void ApplicationGuiTests::nativePianoRollDiscardsAnInterruptedStroke_data() {
    QTest::addColumn<QString>("interruption");
    QTest::newRow("window-hide") << QStringLiteral("hide");
    QTest::newRow("window-change") << QStringLiteral("detach");
    QTest::newRow("clip-reset") << QStringLiteral("clip");
    QTest::newRow("escape") << QStringLiteral("escape");
}

void ApplicationGuiTests::nativePianoRollDiscardsAnInterruptedStroke() {
    QFETCH(QString, interruption);
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    QQuickWindow window;
    window.resize(520, 310);
    PianoRollCanvasItem canvas(window.contentItem());
    canvas.setPosition({20, 20});
    canvas.setSize({460, 250});
    canvas.setDataContext(singingClip);
    canvas.setEditMode(ClipEditorGlobal::DrawNote);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(canvas.centerAt(1920, 60));
    auto &runtime = *context->m_coreRuntime;
    historyManager->reset();
    const auto before = runtime.documentVersion();
    QTest::mousePress(&window, Qt::LeftButton, {}, QPoint(190, 140));
    QTest::mouseMove(&window, QPoint(240, 140));
    QVERIFY(editSessionManager->hasActiveTransaction());
    if (interruption == QStringLiteral("hide"))
        window.hide();
    else if (interruption == QStringLiteral("detach"))
        canvas.setParentItem(nullptr);
    else if (interruption == QStringLiteral("clip"))
        canvas.setDataContext(nullptr);
    else
        QTest::keyClick(&window, Qt::Key_Escape);
    QTRY_VERIFY(!editSessionManager->hasActiveTransaction());
    QTest::mouseRelease(&window, Qt::LeftButton, {}, QPoint(240, 140));
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QCOMPARE(singingClip->notes().count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::selectionToolsDeleteOnlyTheChosenTimeAndKeyRange_data() {
    QTest::addColumn<bool>("backward");
    QTest::addColumn<bool>("rectangle");
    QTest::addColumn<bool>("compact");
    QTest::newRow("interval-forward") << false << false << false;
    QTest::newRow("interval-backward") << true << false << false;
    QTest::newRow("rectangle") << false << true << false;
    QTest::newRow("compact-rectangle") << false << true << true;
}

void ApplicationGuiTests::selectionToolsDeleteOnlyTheChosenTimeAndKeyRange() {
    QFETCH(bool, backward);
    QFETCH(bool, rectangle);
    QFETCH(bool, compact);
    TestSupport::MainWindowFixture host(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault);
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    QList<Automation::NoteDraftDto> drafts;
    for (const auto [start, key] : {
             QPair{480,  60},
             QPair{960,  72},
             QPair{1920, 65}
    }) {
        Automation::NoteDraftDto draft;
        draft.localStart = start;
        draft.length = 240;
        draft.keyIndex = key;
        draft.lyric = QStringLiteral("note-%1").arg(start);
        draft.language = QStringLiteral("eng");
        drafts.append(draft);
    }
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        drafts));
    if (compact) {
        QVERIFY(runtime.project().patchClipProperties(
            commandContext(), {.id = Automation::ClipId(singingClip->id()),
                               .length = 32 * AppGlobal::ticksPerWholeNote,
                               .clipLen = 32 * AppGlobal::ticksPerWholeNote}));
    }
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 3);
    const auto preserved = notes.last()->serialize();
    const auto outsideKeyRange = notes.at(1)->serialize();
    // Keep the drag clear of the vertical auto-scroll edges while its preview frame is captured.
    QVERIFY(window.setEditorPanelVisibility(false, true));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *canvas = window.findChild<PianoRollCanvasItem *>();
    auto *toolbar = window.findChild<ClipEditorToolBarView *>();
    QVERIFY(canvas);
    QVERIFY(toolbar);
    QTRY_VERIFY(canvas && canvas->isVisible());
    auto *input = canvas->window();
    QVERIFY(input && input->isVisible());
    auto *tool = TestSupport::ClipBar::control(*toolbar, rectangle ? QStringLiteral("btnArrow")
                                                                   : QStringLiteral("btnBeam"));
    QVERIFY(tool);
    QTRY_VERIFY(tool->isVisible());
    TestSupport::ClipBar::click(*toolbar, tool);
    QCOMPARE(toolbar->editMode(),
             rectangle ? ClipEditorGlobal::Select : ClipEditorGlobal::IntervalSelect);
    QVERIFY(window.setPianoRollScale(compact ? 0.2 : 1.0, 1.0));
    QVERIFY(window.centerPianoRollAt(singingClip->start(), rectangle ? 60.5 : 66.0));
    if (compact)
        QVERIFY(NoteLyricPresentation::usesCompactRendering(canvas->scaleX()));
    const auto pointAt = [&](const int tick, const int key) {
        return TestSupport::pianoPoint(*canvas, tick, key);
    };
    const auto first = pointAt(360, rectangle ? 62 : 66);
    const auto last = pointAt(1320, rectangle ? 59 : 66);
    QVERIFY(canvas->contains(first));
    QVERIFY(canvas->contains(last));
    const auto press = canvas->mapToScene(backward ? last : first).toPoint();
    const auto release = canvas->mapToScene(backward ? first : last).toPoint();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    QSignalSpy previewFrame(canvas, &EditorCanvasItem::frameSubmitted);
    QTest::mousePress(input, Qt::LeftButton, Qt::NoModifier, press);
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(input->mapToGlobal(release)), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(input, &move);
    canvas->requestSnapshot();
    QTRY_VERIFY(!previewFrame.isEmpty());
    const auto selectingImage = TestSupport::grabQuickItem(*input, *canvas);
    QVERIFY(!selectingImage.isNull());
    QSignalSpy releasedFrame(canvas, &EditorCanvasItem::frameSubmitted);
    QTest::mouseRelease(input, Qt::LeftButton, Qt::NoModifier, release);
    const auto selected = appStatus->selectedNotes.get();
    const auto expectedSelection =
        rectangle ? QSet<int>{notes.at(0)->id()} : QSet<int>{notes.at(0)->id(), notes.at(1)->id()};
    QCOMPARE(QSet<int>(selected.cbegin(), selected.cend()), expectedSelection);
    canvas->requestSnapshot();
    QTRY_VERIFY(!releasedFrame.isEmpty());
    const auto releasedImage = TestSupport::grabQuickItem(*input, *canvas);
    QVERIFY(!releasedImage.isNull() && releasedImage != selectingImage);
    if (compact) {
        const auto position = pointAt(600, 60);
        const auto blank = pointAt(1800, 60);
        QVERIFY(canvas->contains(position));
        QVERIFY(canvas->contains(blank));
        QTest::mouseClick(input, Qt::LeftButton, Qt::NoModifier,
                          canvas->mapToScene(blank).toPoint());
        QVERIFY(appStatus->selectedNotes.get().isEmpty());
        QTest::mouseClick(input, Qt::LeftButton, Qt::NoModifier,
                          canvas->mapToScene(position).toPoint());
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{notes.first()->id()});
    }
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QTRY_VERIFY(canvas->hasActiveFocus());
    QTest::keySequence(input, QKeySequence::Delete);
    QTRY_COMPARE(singingClip->notes().count(), rectangle ? 2 : 1);
    QCOMPARE(singingClip->notes().toList().last()->serialize(), preserved);
    if (rectangle) {
        const auto *unselected = singingClip->findNoteById(notes.at(1)->id());
        QVERIFY(unselected);
        QCOMPARE(unselected->serialize(), outsideKeyRange);
    }
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(singingClip->notes().count(), 3);
    QCOMPARE(singingClip->notes().toList(), notes);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::copyPasteUsesTheActiveClipAndPlaybackPosition() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto sourceId = insertSelectedNote();
    QVERIFY(sourceId >= 0);
    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Singing;
    clip.properties.length = 3840;
    clip.properties.clipLen = 3840;
    const auto inserted =
        runtime.project().insertClips(commandContext(), {
                                                            {.trackId = trackId, .clip = clip}
    });
    QVERIFY(inserted);
    auto *target = dynamic_cast<SingingClip *>(
        context->m_appModel->findClipById(inserted.get().affectedObjects.first().value));
    QVERIFY(target);
    historyManager->reset();
    const auto beforeCopy = runtime.documentVersion();
    clipboardController->copy();
    QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(
        ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams)));
    QCOMPARE(runtime.documentVersion(), beforeCopy);
    QVERIFY(!historyManager->canUndo());

    appStatus->activeClipId = target->id();
    playbackController->setPosition(1200);
    const auto beforePaste = runtime.documentVersion();
    clipboardController->paste();
    QCOMPARE(target->notes().count(), 1);
    QCOMPARE(singingClip->notes().count(), 1);
    const auto *pasted = *target->notes().begin();
    QCOMPARE(pasted->localStart(), 1200);
    QCOMPARE(pasted->length(), 240);
    QCOMPARE(pasted->keyIndex(), 62);
    QCOMPARE(pasted->lyric(), QStringLiteral("hello"));
    QCOMPARE(runtime.documentVersion().revision, beforePaste.revision + 1);
    QVERIFY(historyManager->canUndo());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(target->notes().count(), 0);
    QVERIFY(singingClip->findNoteById(sourceId));
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::cutCopiesThenRemovesSelectionAsOneUndoStep() {
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto noteId = insertSelectedNote();
    QVERIFY(noteId >= 0);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    clipboardController->cut();
    QCOMPARE(singingClip->notes().count(), 0);
    QVERIFY(appStatus->selectedNotes.get().isEmpty());
    QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(
        ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams)));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(singingClip->findNoteById(noteId));
    QTest::mouseClick(pianoWindow.get(), Qt::LeftButton, {}, pointFor(600, 62));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{noteId});
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::wholeClipClipboardUsesSelectedTrackAndPreservesCurves() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto sourceNoteId = insertSelectedNote();
    QVERIFY(sourceNoteId >= 0);
    Automation::CurveDraftDto curve;
    curve.type = Automation::CurveDraftDto::Type::Draw;
    curve.localStart = 0;
    curve.step = 120;
    curve.values = {6200, 6250, 6150};
    QVERIFY(runtime.parameters().replaceParameter(commandContext(),
                                                  Automation::ClipId(singingClip->id()),
                                                  ParamInfo::Pitch, Param::Edited, {curve}));
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Clipboard destination");
    const auto inserted = runtime.project().insertTrack(
        commandContext(), context->m_appModel->tracks().size(), draft);
    QVERIFY(inserted);
    auto *targetTrack = context->m_appModel->tracks().last();
    QVERIFY(targetTrack->id() != trackId.value());
    trackController->setSelectedClips({singingClip->id()});
    historyManager->reset();
    const auto beforeCopy = runtime.documentVersion();
    trackController->copySelectedClips();
    QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(
        ControllerGlobal::ElemMimeType.at(ControllerGlobal::Clip)));
    QCOMPARE(runtime.documentVersion(), beforeCopy);
    QVERIFY(!historyManager->canUndo());

    trackController->setSelectedTrackIndex(context->m_appModel->tracks().size() - 1);
    playbackController->setPosition(1200);
    const auto beforePaste = runtime.documentVersion();
    clipboardController->paste();
    QCOMPARE(targetTrack->clips().count(), 1);
    const auto *pasted = dynamic_cast<SingingClip *>(*targetTrack->clips().begin());
    QVERIFY(pasted);
    QCOMPARE(pasted->start(), 1200);
    QCOMPARE(pasted->notes().count(), 1);
    QCOMPARE((*pasted->notes().begin())->localStart(), 480);
    QCOMPARE((*pasted->notes().begin())->lyric(), QStringLiteral("hello"));
    const auto parameter = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                             Automation::ClipId(pasted->id()),
                                                             ParamInfo::Pitch, Param::Edited);
    QVERIFY(parameter);
    QCOMPARE(parameter.get().curves.size(), 1);
    QCOMPARE(parameter.get().curves.first().localStart, curve.localStart);
    QCOMPARE(parameter.get().curves.first().step, curve.step);
    QCOMPARE(parameter.get().curves.first().values, curve.values);
    QCOMPARE(runtime.documentVersion().revision, beforePaste.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(targetTrack->clips().count(), 0);
    QVERIFY(singingClip->findNoteById(sourceNoteId));
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::invalidClipboardDoesNotEdit_data() {
    QTest::addColumn<QString>("format");
    QTest::addColumn<QByteArray>("bytes");
    const auto notes = ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams);
    QTest::newRow("unrelated-text") << QStringLiteral("text/plain") << QByteArray("hello");
    QTest::newRow("malformed-note-json") << notes << QByteArray("{broken");
    QTest::newRow("empty-note-payload") << notes << QByteArray("{}");
}

void ApplicationGuiTests::invalidClipboardDoesNotEdit() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    QFETCH(QString, format);
    QFETCH(QByteArray, bytes);
    auto &runtime = *context->m_coreRuntime;
    auto mime = std::make_unique<QMimeData>();
    mime->setData(format, bytes);
    QApplication::clipboard()->setMimeData(mime.release());
    const auto before = runtime.documentVersion();
    clipboardController->paste();
    QCOMPARE(singingClip->notes().count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoGroupDragClampsTheSelectedNotesAtTheKeyboardLimits_data() {
    QTest::addColumn<int>("boundaryKey");
    QTest::addColumn<int>("targetKey");
    QTest::newRow("upper-key-limit") << 127 << 64;
    QTest::newRow("lower-key-limit") << 0 << 60;
}

void ApplicationGuiTests::pianoGroupDragClampsTheSelectedNotesAtTheKeyboardLimits() {
    QFETCH(int, boundaryKey);
    QFETCH(int, targetKey);
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto first = insertSelectedNote();
    QVERIFY(first >= 0);
    Automation::NoteDraftDto boundary;
    boundary.localStart = 960;
    boundary.length = 240;
    boundary.keyIndex = boundaryKey;
    boundary.lyric = QStringLiteral("boundary");
    boundary.language = QStringLiteral("eng");
    const auto inserted = runtime.notes().insertNotes(
        commandContext(), Automation::ClipId(singingClip->id()), {boundary});
    QVERIFY(inserted && inserted.get().affectedObjects.size() == 1);
    const auto second = inserted.get().affectedObjects.first().value;
    appStatus->selectedNotes = QList<int>{first, second};
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    historyManager->reset();
    const auto before = runtime.documentVersion();

    auto &window = *pianoWindow;
    const auto from = pointFor(600, 62);
    const auto to = pointFor(1080, targetKey);
    QTest::mousePress(&window, Qt::LeftButton, {}, from);
    moveNotePointer(window, to);
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 2);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QCOMPARE(runtime.documentVersion(), before);
    QTest::mouseRelease(&window, Qt::LeftButton, {}, to);

    const auto *movedFirst = singingClip->findNoteById(first);
    const auto *movedSecond = singingClip->findNoteById(second);
    QVERIFY(movedFirst && movedSecond);
    QCOMPARE(movedFirst->localStart(), 960);
    QCOMPARE(movedFirst->keyIndex(), 62);
    QCOMPARE(movedSecond->localStart(), 1440);
    QCOMPARE(movedSecond->keyIndex(), boundaryKey);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoControlModifierDuringNoteDrag() {
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto id = insertSelectedNote();
    QVERIFY(id >= 0);
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    auto &window = *pianoWindow;
    const auto center = pointFor(600, 62);

    QTest::mousePress(&window, Qt::LeftButton, Qt::ControlModifier, center);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{id});
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::ControlModifier, center);
    QVERIFY(appStatus->selectedNotes.get().isEmpty());

    const auto press = pointFor(540, 62);
    QTest::mousePress(&window, Qt::LeftButton, {}, press);
    QTest::keyPress(&window, Qt::Key_Control);
    const auto stationaryPreviews = appStatus->pianoRollNoteEditPreview.get();
    for (const auto &preview : stationaryPreviews) {
        QCOMPARE(preview.rStart, 480);
        QCOMPARE(preview.keyIndex, 62);
    }
    QTest::keyRelease(&window, Qt::Key_Control);
    QTest::mouseRelease(&window, Qt::LeftButton, {}, press);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    const auto destination = pointFor(1140, 64);
    const auto source = pointFor(660, 62);
    QTest::mousePress(&window, Qt::LeftButton, Qt::ControlModifier, source);
    moveNotePointer(window, destination, Qt::ControlModifier);
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().rStart, 960);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::ControlModifier, destination);
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QCOMPARE(singingClip->notes().count(), 2);
    const auto *note = singingClip->findNoteById(id);
    QVERIFY(note);
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->keyIndex(), 62);
    const auto *copy = singingClip->notes().toList().last();
    QCOMPARE(copy->localStart(), 960);
    QCOMPARE(copy->keyIndex(), 64);
    QCOMPARE(copy->length(), note->length());
    QCOMPARE(copy->lyric(), note->lyric());
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{copy->id()});
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::inlinePronunciationCommitsAndCancels() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    Automation::NoteDraftDto draft;
    draft.localStart = 480;
    draft.length = 480;
    draft.keyIndex = 62;
    draft.lyric = QStringLiteral("la");
    draft.language = QStringLiteral("eng");
    draft.pronunciation.edited = QStringLiteral("l aa");
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {draft}));
    auto *note = *singingClip->notes().begin();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    const auto position = pointFor(720, 61.5) + QPoint(0, 7);
    const auto field = [&]() -> QQuickItem * {
        auto *item = window.activeFocusItem();
        return item && item->objectName() == QStringLiteral("inlineEditTextField") ? item
                                                                                  : nullptr;
    };
    const auto edit = [&] {
        QVERIFY(canvas.contains(canvas.mapFromScene(position)));
        QTest::mouseDClick(&window, Qt::LeftButton, {}, position);
        QTest::mouseRelease(&window, Qt::LeftButton, {}, position);
        QTRY_VERIFY(field());
        auto *accessible = QAccessible::queryAccessibleInterface(field());
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), PianoRollCanvasItem::tr("Pronunciation"));
    };
    const auto replace = [&](const QString &text) {
        QTest::keySequence(&window, QKeySequence::SelectAll);
        QInputMethodEvent input;
        input.setCommitString(text);
        QCoreApplication::sendEvent(&window, &input);
        QCOMPARE(field()->property("text").toString(), text);
    };
    historyManager->reset();
    edit();
    if (QTest::currentTestFailed())
        return;
    replace(QStringLiteral("  m aa  "));
    QCOMPARE(note->pronunciation().edited, QStringLiteral("l aa"));
    QTest::keyClick(&window, Qt::Key_Return);
    QTRY_VERIFY(!field());
    QCOMPARE(note->pronunciation().edited, QStringLiteral("m aa"));
    const auto *beforeCancel = historyManager->nextUndoEntry();
    QVERIFY(beforeCancel);
    edit();
    if (QTest::currentTestFailed())
        return;
    replace(QStringLiteral("discarded"));
    QTest::keyClick(&window, Qt::Key_Escape);
    QTRY_VERIFY(!field());
    QCOMPARE(note->pronunciation().edited, QStringLiteral("m aa"));
    QCOMPARE(historyManager->nextUndoEntry(), beforeCancel);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(note->pronunciation().edited, QStringLiteral("l aa"));
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(note->pronunciation().edited, QStringLiteral("m aa"));
}

int ApplicationGuiTests::insertSelectedNote() {
    Automation::NoteDraftDto note;
    note.localStart = 480;
    note.length = 240;
    note.keyIndex = 62;
    note.lyric = QStringLiteral("hello");
    note.language = QStringLiteral("eng");
    const auto inserted = context->m_coreRuntime->notes().insertNotes(
        commandContext(), Automation::ClipId(singingClip->id()), {note});
    if (!inserted || inserted.get().affectedObjects.isEmpty())
        return -1;
    const auto id = inserted.get().affectedObjects.first().value;
    appStatus->selectedNotes = QList<int>{id};
    return id;
}

void ApplicationGuiTests::inlineLyricsCommitNavigateAndCancel() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    QList<Automation::NoteDraftDto> drafts;
    for (int index = 0; index < 2; ++index) {
        Automation::NoteDraftDto note;
        note.localStart = 480 + index * 480;
        note.length = 480;
        note.keyIndex = 62;
        note.lyric = index == 0 ? QStringLiteral("one") : QStringLiteral("two");
        note.language = QStringLiteral("eng");
        drafts.append(note);
    }
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        drafts));
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 2);
    auto *first = notes.first();
    auto *second = notes.last();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto *window = pianoWindow.get();
    auto *canvas = pianoCanvas();
    QVERIFY(window && canvas);
    pianoWindow->view().onEditModeChanged(ClipEditorGlobal::Select);
    const auto activeEditor = [window]() -> QQuickItem * {
        auto *field = window->activeFocusItem();
        return field && field->isVisible() && field->objectName() == "inlineEditTextField"
                   ? field : nullptr;
    };
    QPointer<QQuickItem> input;
    const auto editFirst = [&] {
        const auto position = pointFor(720, 62);
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, position);
        QTRY_VERIFY(input = activeEditor());
    };
    const auto replaceText = [&](const QString &text) {
        QVERIFY(input && input == activeEditor());
        QTest::keySequence(window, QKeySequence::SelectAll);
        QGuiApplication::clipboard()->setText(text);
        QTest::keySequence(window, QKeySequence::Paste);
        QCOMPARE(input->property("text").toString(), text);
    };
    historyManager->reset();
    editFirst();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(input->property("selectedText").toString(), QStringLiteral("one"));
#if QT_CONFIG(accessibility)
    const auto *accessible = QAccessible::queryAccessibleInterface(input);
    QVERIFY(accessible);
    QCOMPARE(accessible->text(QAccessible::Name), PianoRollCanvasItem::tr("Lyric"));
#endif
    const auto contextPoint = input->mapToScene(input->boundingRect().center()).toPoint();
    QContextMenuEvent contextMenu(QContextMenuEvent::Mouse, contextPoint,
                                  window->mapToGlobal(contextPoint));
    QCoreApplication::sendEvent(window, &contextMenu);
    QTRY_VERIFY(input->property("menuVisible").toBool());
    auto *menuWindow = static_cast<QWindow *>(window);
    for (auto *popup : QGuiApplication::topLevelWindows()) {
        if (popup->isVisible() && popup->type() == Qt::Popup &&
            window->isAncestorOf(popup, QWindow::IncludeTransients)) {
            menuWindow = popup;
            break;
        }
    }
    QTest::keyClick(menuWindow, Qt::Key_Escape);
    QTRY_VERIFY(!input->property("menuVisible").toBool());
    QTRY_COMPARE(activeEditor(), input.data());
    QCOMPARE(first->lyric(), QStringLiteral("one"));
    QVERIFY(!historyManager->canUndo());

    const auto prefix = QStringLiteral("A much longer replacement for this note ");
    const auto kana = QString::fromUtf8("\xe3\x81\xbf");
    const auto replacement = prefix + kana;
    replaceText(QStringLiteral("  ") + prefix);
    if (QTest::currentTestFailed())
        return;
    QInputMethodEvent composing(QStringLiteral("mi"), {});
    QCoreApplication::sendEvent(input, &composing);
    QCOMPARE(input->property("preeditText").toString(), QStringLiteral("mi"));
    QInputMethodEvent composition;
    composition.setCommitString(kana + QStringLiteral("  "));
    QCoreApplication::sendEvent(input, &composition);
    QCOMPARE(first->lyric(), QStringLiteral("one"));
    QVERIFY(!historyManager->canUndo());
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(!input->isVisible());
    QCOMPARE(first->lyric(), replacement);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(first->lyric(), QStringLiteral("one"));
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));

    const auto previousDefaultLyrics = appOptions->general()->defaultLyrics;
    const auto restoreDefaultLyrics =
        qScopeGuard([&] { appOptions->general()->defaultLyrics = previousDefaultLyrics; });
    appOptions->general()->defaultLyrics[QStringLiteral("eng")] = QStringLiteral("ah");
    const auto beforeEmptyLyric = runtime.documentVersion();
    const auto beforeEmptyLyricModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *beforeEmptyLyricUndo = historyManager->nextUndoEntry();
    editFirst();
    if (QTest::currentTestFailed())
        return;
    QTest::keySequence(window, QKeySequence::SelectAll);
    QTest::keyClick(window, Qt::Key_Backspace);
    QVERIFY(input->property("text").toString().isEmpty());
    QCOMPARE(first->lyric(), replacement);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(!input->isVisible());
    QCOMPARE(first->lyric(), QStringLiteral("ah"));
    QCOMPARE(runtime.documentVersion().revision, beforeEmptyLyric.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeEmptyLyricModel);
    QCOMPARE(historyManager->nextUndoEntry(), beforeEmptyLyricUndo);

    const auto beforeHover = runtime.documentVersion();
    const auto *beforeHoverUndo = historyManager->nextUndoEntry();
    QVERIFY(canvas->setViewScale(0.5, 2.0));
    canvas->centerAt(720, 62);
    const auto lyricIsShown = [&] {
        for (const auto *tooltip : canvas->findChildren<ToolTip *>()) {
            QTextDocument text;
            text.setHtml(tooltip->title());
            if (tooltip->isVisible() && text.toPlainText() == first->lyric())
                return true;
        }
        return false;
    };
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    TestSupport::hoverWindowAtGlobal(*window, window->mapToGlobal(pointFor(720, 62)));
    QTRY_VERIFY(lyricIsShown());
    TestSupport::hoverWindowAtGlobal(*window, window->mapToGlobal(pointFor(1800, 64)));
    QTRY_VERIFY(!lyricIsShown());
    QCOMPARE(runtime.documentVersion(), beforeHover);
    QCOMPARE(historyManager->nextUndoEntry(), beforeHoverUndo);
    QVERIFY(canvas->setViewScale(1.0, 1.0));
    canvas->centerAt(960, 60);

    editFirst();
    if (QTest::currentTestFailed())
        return;
    replaceText(QStringLiteral("first tab"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Tab);
    QCOMPARE(first->lyric(), QStringLiteral("first tab"));
    QTRY_VERIFY(input = activeEditor());
    QCOMPARE(input->property("text").toString(), QStringLiteral("two"));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{second->id()});
    replaceText(QStringLiteral("second tab"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Backtab);
    QCOMPARE(second->lyric(), QStringLiteral("second tab"));
    QTRY_VERIFY(input = activeEditor());
    QCOMPARE(input->property("text").toString(), QStringLiteral("first tab"));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{first->id()});
    const auto *beforeCancel = historyManager->nextUndoEntry();
    replaceText(QStringLiteral("discarded"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!input->isVisible());
    QCOMPARE(first->lyric(), QStringLiteral("first tab"));
    QCOMPARE(historyManager->nextUndoEntry(), beforeCancel);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(second->lyric(), QStringLiteral("two"));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(first->lyric(), replacement);

    const auto removedId = first->id();
    const auto beforeRemoval = TestSupport::projectSnapshot(*context->m_appModel);
    editFirst();
    if (QTest::currentTestFailed())
        return;
    replaceText(QStringLiteral("uncommitted text"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(runtime.notes().removeNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {Automation::NoteId(removedId)}));
    QTRY_VERIFY(!input || !input->isVisible());
    QVERIFY(!singingClip->findNoteById(removedId));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeRemoval);
    QVERIFY(!activeEditor());
}
