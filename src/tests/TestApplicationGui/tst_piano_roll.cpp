#include "tst_application_gui.h"
#include "../TestSupport/QuickClipToolbar.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/QuickPianoCoordinates.h"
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
#include "UI/Views/ClipEditor/PianoRoll/NoteView.h"
#include "UI/Views/ClipEditor/PianoRoll/NoteLyricPresentation.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollContextMenuController.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsScene.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollRhiWidget.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include "UI/Views/ClipEditor/PianoRoll/PronunciationView.h"
#include "UI/Views/ClipEditor/PianoRoll/SplitLineIndicator.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "UI/Window/MainWindow.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/PointerEvents.h"

#include <lite/GUI/Controls/InlineTextEditOverlay.h>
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
#include <QSignalSpy>
#include <QLineEdit>
#include <QMimeData>
#include <QScopeGuard>
#include <QAbstractButton>
#include <QTextDocument>
#include <QMap>
#include <QQuickWindow>
#include <QAccessible>

#include <algorithm>

namespace {
    void replaceInlineText(QLineEdit *editor, const QString &text) {
        QVERIFY(editor);
        QTRY_VERIFY(editor->isVisible() && editor->hasFocus());
        QTest::keySequence(editor, QKeySequence::SelectAll);
        QTest::keyClicks(editor, text);
        QCOMPARE(editor->text(), text);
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

void ApplicationGuiTests::createPianoRoll() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    scene = std::make_unique<PianoRollGraphicsScene>();
    view = std::make_unique<PianoRollGraphicsView>(scene.get());
    view->resize(900, 500);
    view->setDataContext(singingClip);
    view->setEditMode(ClipEditorGlobal::DrawNote);
    view->setAnimationEnabled(false);
    view->show();
    QVERIFY(QTest::qWaitForWindowExposed(view.get()));
    view->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(view.get()));
    view->setFocus();
    QTRY_VERIFY(view->hasFocus() && view->viewport()->width() > 800);
    view->setViewportScale(1.0, 1.0);
    view->setViewportCenterAt(1920, 60, false);
    QCoreApplication::processEvents();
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
    editor.resize(640, 340);
    editor.setDataContext(singingClip);
    editor.onEditModeChanged(ClipEditorGlobal::DrawNote);
    auto *widgetCanvas = editor.findChild<PianoRollRhiWidget *>();
    QVERIFY(widgetCanvas);
    auto &canvas = *widgetCanvas->quickCanvas();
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
    QCOMPARE(canvas.window(), widgetCanvas->quickWindow());
    editor.show();
    QTRY_VERIFY(widgetCanvas->isVisible());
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
    auto *controller = window.controls()->findChild<PianoRollRhiWidget *>();
    auto *toolbar = window.controls()->findChild<ClipEditorToolBarView *>();
    QVERIFY(controller);
    QVERIFY(toolbar);
    auto *canvas = controller->quickCanvas();
    QTRY_VERIFY(canvas && canvas->isVisible());
    auto *input = TestSupport::quickInputWindow(controller, canvas);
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
    QSignalSpy previewFrame(controller, &EditorRhiWidget::frameSubmitted);
    QTest::mousePress(input, Qt::LeftButton, Qt::NoModifier, press);
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(input->mapToGlobal(release)), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(input, &move);
    controller->requestFrame();
    QTRY_VERIFY(!previewFrame.isEmpty());
    const auto selectingImage = TestSupport::grabQuickItem(*input, *canvas);
    QVERIFY(!selectingImage.isNull());
    QSignalSpy releasedFrame(controller, &EditorRhiWidget::frameSubmitted);
    QTest::mouseRelease(input, Qt::LeftButton, Qt::NoModifier, release);
    const auto selected = appStatus->selectedNotes.get();
    const auto expectedSelection =
        rectangle ? QSet<int>{notes.at(0)->id()} : QSet<int>{notes.at(0)->id(), notes.at(1)->id()};
    QCOMPARE(QSet<int>(selected.cbegin(), selected.cend()), expectedSelection);
    controller->requestFrame();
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
    createPianoRoll();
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
    createPianoRoll();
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
    QCOMPARE(sceneNoteCount(noteId), 1);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::wholeClipClipboardUsesSelectedTrackAndPreservesCurves() {
    createPianoRoll();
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
    QCOMPARE(sceneNoteCount(sourceNoteId), 1);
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
    createPianoRoll();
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
    QCOMPARE(sceneNoteCount(-1), 0);
}

void ApplicationGuiTests::pianoErasingRestoresSceneItemsOnCancelAndUndo() {
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto firstId = insertSelectedNote();
    QVERIFY(firstId >= 0);
    Automation::NoteDraftDto second;
    second.localStart = 960;
    second.length = 240;
    second.keyIndex = 64;
    second.lyric = QStringLiteral("world");
    second.language = QStringLiteral("eng");
    const auto inserted = runtime.notes().insertNotes(
        commandContext(), Automation::ClipId(singingClip->id()), {second});
    QVERIFY(inserted);
    const auto secondId = inserted.get().affectedObjects.first().value;
    historyManager->reset();
    const auto before = runtime.documentVersion();
    view->setEditMode(ClipEditorGlobal::EraseNote);
    const auto first = pointFor(600, 62);
    const auto last = pointFor(1080, 64);
    const auto release = qScopeGuard(
        [&] { QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, last); });
    QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, first);
    QCOMPARE(sceneNoteCount(firstId), 0);
    QMouseEvent move(QEvent::MouseMove, QPointF(last), QPointF(view->viewport()->mapToGlobal(last)),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &move);
    QCOMPARE(sceneNoteCount(secondId), 0);
    QCOMPARE(singingClip->notes().count(), 2);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QTest::keyClick(view.get(), Qt::Key_Escape);
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, last);
    QCOMPARE(sceneNoteCount(firstId), 1);
    QCOMPARE(sceneNoteCount(secondId), 1);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(appStatus->pianoRollNoteErasePreview.get().isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, first);
    QVERIFY(!singingClip->findNoteById(firstId));
    QVERIFY(singingClip->findNoteById(secondId));
    QCOMPARE(sceneNoteCount(firstId), 0);
    QCOMPARE(sceneNoteCount(secondId), 1);
    QVERIFY(appStatus->pianoRollNoteErasePreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(singingClip->findNoteById(firstId));
    QCOMPARE(sceneNoteCount(firstId), 1);
    QCOMPARE(sceneNoteCount(secondId), 1);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoSplitIndicatorFollowsTheMouseAndMatchesTheEdit() {
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto noteId = insertSelectedNote();
    QVERIFY(noteId >= 0);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    view->setEditMode(ClipEditorGlobal::SplitNote);
    SplitLineIndicator *indicator = nullptr;
    for (auto *item : scene->items()) {
        if (auto *line = dynamic_cast<SplitLineIndicator *>(item))
            indicator = line;
    }
    QVERIFY(indicator);
    const auto hover = [&](const QPoint &position) {
        QMouseEvent move(QEvent::MouseMove, QPointF(position),
                         QPointF(view->viewport()->mapToGlobal(position)), Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &move);
    };
    const auto point = pointFor(610, 62);
    hover(point);
    QVERIFY(indicator->isVisible());
    QVERIFY(!indicator->path().isEmpty());
    QCOMPARE(indicator->lastNoteView(), sceneNote(noteId));
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(singingClip->notes().count(), 1);
    hover(pointFor(1200, 70));
    QVERIFY(!indicator->isVisible());
    hover(point);
    QVERIFY(indicator->isVisible());
    QVERIFY(!indicator->path().isEmpty());
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, point);
    QCOMPARE(singingClip->notes().count(), 2);
    const auto *original = singingClip->findNoteById(noteId);
    QVERIFY(original);
    QCOMPARE(original->localStart(), 480);
    QCOMPARE(original->length(), 120);
    const auto *continuation = singingClip->notes().toList().last();
    QVERIFY(continuation->id() != noteId);
    QCOMPARE(continuation->localStart(), 600);
    QCOMPARE(continuation->length(), 120);
    QCOMPARE(continuation->keyIndex(), original->keyIndex());
    QCOMPARE(continuation->lyric(), QStringLiteral("-"));
    const auto continuationId = continuation->id();
    QCOMPARE(sceneNoteCount(continuationId), 1);
    QVERIFY(!indicator->isVisible());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(singingClip->findNoteById(noteId)->length(), 240);
    QCOMPARE(sceneNoteCount(noteId), 1);
    QCOMPARE(sceneNoteCount(continuationId), 0);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::drawingCommitsOnceAndUndoRedoUpdatesTheScene_data() {
    QTest::addColumn<bool>("usePen");
    QTest::addColumn<bool>("doubleClickWithSelectTool");
    QTest::newRow("mouse") << false << false;
    QTest::newRow("pen-tip-with-side-button-noise") << true << false;
    QTest::newRow("select-tool-double-click") << false << true;
}

void ApplicationGuiTests::drawingCommitsOnceAndUndoRedoUpdatesTheScene() {
    QFETCH(bool, usePen);
    QFETCH(bool, doubleClickWithSelectTool);
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    if (doubleClickWithSelectTool)
        view->setEditMode(ClipEditorGlobal::Select);
    auto &runtime = *context->m_coreRuntime;
    constexpr int startTick = 480;
    constexpr int endTick = 960;
    constexpr int key = 60;
    const auto press = pointFor(startTick + 30, key);
    const auto release = pointFor(endTick + 30, key);
    QVERIFY(view->viewport()->rect().contains(press));
    QVERIFY(view->viewport()->rect().contains(release));
    const auto before = runtime.documentVersion();
    QVERIFY(singingClip->notes().count() == 0);
    QVERIFY(!historyManager->canUndo());

    const QPointingDevice pen(
        QStringLiteral("Fixture drawing pen"), 1003, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const auto promotedMouse = [&](QEvent::Type type, const QPoint &position) {
        const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        const auto buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, position, view->viewport()->mapToGlobal(position), button, buttons,
                          Qt::NoModifier, &pen);
        QApplication::sendEvent(view->viewport(), &event);
    };
    const auto cleanup = qScopeGuard([&] {
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(view.get(), &deactivate);
    });
    QSignalSpy menus(view.get(), &PianoRollGraphicsView::contextMenuRequested);
    if (usePen) {
        // Feed the unclaimed tablet event and its externally promoted mouse pair.
        QVERIFY(!TestSupport::sendTabletEvent(*view->viewport(), pen, QEvent::TabletPress, press,
                                              0.7, Qt::LeftButton, Qt::LeftButton));
        promotedMouse(QEvent::MouseButtonPress, press);
    } else if (doubleClickWithSelectTool) {
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
    } else {
        QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
    }
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    QVERIFY(singingClip->notes().count() == 0);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.documentVersion() == before);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(sceneNoteCount(-1), 1);

    if (usePen) {
        QVERIFY(!TestSupport::sendTabletEvent(*view->viewport(), pen, QEvent::TabletMove, release,
                                              0.7, Qt::NoButton, Qt::LeftButton));
        promotedMouse(QEvent::MouseMove, release);
    } else {
        QMouseEvent move(QEvent::MouseMove, QPointF(release),
                         QPointF(view->viewport()->mapToGlobal(release)), Qt::NoButton,
                         Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &move);
    }
    const auto preview = appStatus->pianoRollNoteEditPreview.get();
    QCOMPARE(preview.size(), 1);
    QCOMPARE(preview.first().rStart, startTick);
    QCOMPARE(preview.first().length, endTick - startTick);
    QCOMPARE(preview.first().keyIndex, key);
    QVERIFY(singingClip->notes().count() == 0);
    QVERIFY(runtime.documentVersion() == before);

    if (usePen) {
        QVERIFY(TestSupport::sendTabletEvent(*view->viewport(), pen, QEvent::TabletPress, release,
                                             0.7, Qt::RightButton,
                                             Qt::LeftButton | Qt::RightButton));
        QVERIFY(TestSupport::sendTabletEvent(*view->viewport(), pen, QEvent::TabletRelease, release,
                                             0.7, Qt::RightButton, Qt::LeftButton));
        QContextMenuEvent platformCopy(QContextMenuEvent::Mouse, release,
                                       view->viewport()->mapToGlobal(release));
        platformCopy.setAccepted(false);
        QApplication::sendEvent(view->viewport(), &platformCopy);
        QVERIFY(platformCopy.isAccepted());
        QCOMPARE(appStatus->pianoRollNoteEditPreview.get(), preview);
        QCOMPARE(sceneNoteCount(-1), 1);
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(menus.isEmpty());
        QVERIFY(!TestSupport::sendTabletEvent(*view->viewport(), pen, QEvent::TabletRelease,
                                              release, 0.0, Qt::LeftButton, Qt::NoButton));
        promotedMouse(QEvent::MouseButtonRelease, release);
    } else {
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, release);
    }
    QTRY_COMPARE(singingClip->notes().count(), 1);
    const auto *note = *singingClip->notes().begin();
    const auto noteId = note->id();
    QCOMPARE(note->localStart(), startTick);
    QCOMPARE(note->length(), endTick - startTick);
    QCOMPARE(note->keyIndex(), key);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(historyManager->canUndo());
    QVERIFY(!historyManager->canRedo());
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
    QCOMPARE(view->selectedNotesId(), QList<int>{noteId});
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{noteId});
    QCOMPARE(sceneNoteCount(noteId), 1);
    QCOMPARE(sceneNoteCount(-1), 0);

    const auto undone = runtime.history().undo(commandContext());
    QVERIFY(undone && undone.get().changed);
    QTRY_VERIFY(singingClip->notes().count() == 0);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    QCOMPARE(sceneNoteCount(noteId), 0);
    QVERIFY(view->selectedNotesId().isEmpty());

    const auto redone = runtime.history().redo(commandContext());
    QVERIFY(redone && redone.get().changed);
    QTRY_COMPARE(singingClip->notes().count(), 1);
    const auto *restored = singingClip->findNoteById(noteId);
    QVERIFY(restored);
    QCOMPARE(restored->localStart(), startTick);
    QCOMPARE(restored->length(), endTick - startTick);
    QCOMPARE(restored->keyIndex(), key);
    QCOMPARE(sceneNoteCount(noteId), 1);
    QVERIFY(historyManager->canUndo());
    QVERIFY(!historyManager->canRedo());
}

void ApplicationGuiTests::draggingExistingNoteCommitsOrCancels_data() {
    QTest::addColumn<bool>("cancel");
    QTest::addColumn<int>("requestedKey");
    QTest::addColumn<int>("boundaryKey");
    QTest::addColumn<int>("expectedKey");
    QTest::newRow("release-commits") << false << 64 << -1 << 64;
    QTest::newRow("escape-cancels") << true << 64 << -1 << 64;
    QTest::newRow("selected-group-at-upper-key-limit") << false << 64 << 127 << 62;
    QTest::newRow("selected-group-at-lower-key-limit") << false << 60 << 0 << 62;
}

void ApplicationGuiTests::draggingExistingNoteCommitsOrCancels() {
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    QFETCH(bool, cancel);
    QFETCH(int, requestedKey);
    QFETCH(int, boundaryKey);
    QFETCH(int, expectedKey);
    auto &runtime = *context->m_coreRuntime;
    const auto noteId = insertSelectedNote();
    QVERIFY(noteId >= 0);
    int boundaryNoteId = -1;
    if (boundaryKey >= 0) {
        Automation::NoteDraftDto boundary;
        boundary.localStart = 960;
        boundary.length = 240;
        boundary.keyIndex = boundaryKey;
        boundary.lyric = QStringLiteral("boundary");
        boundary.language = QStringLiteral("eng");
        const auto inserted = runtime.notes().insertNotes(
            commandContext(), Automation::ClipId(singingClip->id()), {boundary});
        QVERIFY(inserted && inserted.get().affectedObjects.size() == 1);
        boundaryNoteId = inserted.get().affectedObjects.first().value;
        appStatus->selectedNotes = QList<int>{noteId, boundaryNoteId};
        QVERIFY(sceneNote(boundaryNoteId) && sceneNote(boundaryNoteId)->isSelected());
    }
    view->setEditMode(ClipEditorGlobal::Select);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeContents = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *item = sceneNote(noteId);
    QVERIFY(item);
    const auto originalPosition = item->scenePos();
    const auto press = pointFor(600, 62);
    const auto release = pointFor(1080, requestedKey);
    QVERIFY(view->viewport()->rect().contains(press));
    QVERIFY(view->viewport()->rect().contains(release));
    QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(view->viewport()->mapToGlobal(release)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &move);
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), boundaryKey >= 0 ? 2 : 1);
    QMap<int, AppStatus::NoteEditPreview> previews;
    for (const auto &preview : appStatus->pianoRollNoteEditPreview.get())
        previews.insert(preview.id, preview);
    QVERIFY(previews.contains(noteId));
    const auto preview = previews.value(noteId);
    QCOMPARE(preview.rStart, 960);
    QCOMPARE(preview.length, 240);
    QCOMPARE(preview.keyIndex, expectedKey);
    QCOMPARE(item->startOffset(), 480);
    QCOMPARE(item->keyOffset(), expectedKey - 62);
    if (boundaryKey >= 0) {
        QVERIFY(previews.contains(boundaryNoteId));
        QCOMPARE(previews.value(boundaryNoteId).rStart, 1440);
        QCOMPARE(previews.value(boundaryNoteId).keyIndex, boundaryKey);
    }
    QVERIFY(item->scenePos() != originalPosition);
    QCOMPARE(singingClip->findNoteById(noteId)->localStart(), 480);
    QCOMPARE(singingClip->findNoteById(noteId)->keyIndex(), 62);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editSessionManager->hasActiveTransaction());

    if (cancel)
        QTest::keyClick(view.get(), Qt::Key_Escape);
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
    QCOMPARE(sceneNoteCount(noteId), 1);
    item = sceneNote(noteId);
    QVERIFY(item);
    QCOMPARE(item->startOffset(), 0);
    QCOMPARE(item->keyOffset(), 0);
    const auto *note = singingClip->findNoteById(noteId);
    QVERIFY(note);
    QCOMPARE(note->localStart(), cancel ? 480 : 960);
    QCOMPARE(note->keyIndex(), cancel ? 62 : expectedKey);
    if (boundaryKey >= 0) {
        const auto *boundary = singingClip->findNoteById(boundaryNoteId);
        QVERIFY(boundary);
        QCOMPARE(boundary->localStart(), 1440);
        QCOMPARE(boundary->keyIndex(), boundaryKey);
        const auto *boundaryItem = sceneNote(boundaryNoteId);
        QVERIFY(boundaryItem);
        QCOMPARE(boundaryItem->keyOffset(), 0);
    }
    QCOMPARE(item->rStart(), note->localStart());
    QCOMPARE(item->keyIndex(), note->keyIndex());
    if (cancel) {
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(item->scenePos(), originalPosition);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
        QVERIFY(!historyManager->canUndo());
        return;
    }
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    const auto afterContents = TestSupport::projectSnapshot(*context->m_appModel);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(singingClip->findNoteById(noteId)->localStart(), 480);
    QCOMPARE(singingClip->findNoteById(noteId)->keyIndex(), 62);
    QVERIFY(sceneNote(noteId));
    QCOMPARE(sceneNote(noteId)->scenePos(), originalPosition);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(singingClip->findNoteById(noteId)->localStart(), 960);
    QCOMPARE(singingClip->findNoteById(noteId)->keyIndex(), expectedKey);
    QVERIFY(sceneNote(noteId));
    QCOMPARE(sceneNote(noteId)->rStart(), 960);
    QCOMPARE(sceneNote(noteId)->keyIndex(), expectedKey);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), afterContents);
}

void ApplicationGuiTests::ctrlDraggingANoteCopiesTheSelectionAndLeavesTheSources() {
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto noteId = insertSelectedNote();
    QVERIFY(noteId >= 0);
    view->setEditMode(ClipEditorGlobal::Select);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeContents = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *item = sceneNote(noteId);
    QVERIFY(item);
    const auto originalPosition = item->scenePos();
    const auto press = pointFor(600, 62);
    const auto release = pointFor(1080, 64);
    QVERIFY(view->viewport()->rect().contains(press));
    QVERIFY(view->viewport()->rect().contains(release));

    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{noteId});
    // A Ctrl click that never moves deselects on release, not on press.
    QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::ControlModifier, press);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{noteId});
    QCOMPARE(item->startOffset(), 0);
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::ControlModifier, press);
    QVERIFY(appStatus->selectedNotes.get().isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);

    // Ctrl held before the press copies as well, the way the other DAWs do it.
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
    QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::ControlModifier, press);
    QMouseEvent copyMove(QEvent::MouseMove, QPointF(release),
                         QPointF(view->viewport()->mapToGlobal(release)), Qt::NoButton,
                         Qt::LeftButton, Qt::ControlModifier);
    QApplication::sendEvent(view->viewport(), &copyMove);
    // The note stays on its model geometry and only the thumbnails show the copy.
    QCOMPARE(item->startOffset(), 0);
    QCOMPARE(item->keyOffset(), 0);
    QCOMPARE(item->scenePos(), originalPosition);
    QCOMPARE(item->rStart(), 480);
    QCOMPARE(item->keyIndex(), 62);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().rStart, 960);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().length, 240);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().keyIndex, 64);

    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::ControlModifier, release);
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    // The opaque copies replace the translucent previews instead of stacking on top.
    QCOMPARE(sceneNoteCount(-1), 0);
    const auto *source = singingClip->findNoteById(noteId);
    QVERIFY(source);
    QCOMPARE(source->localStart(), 480);
    QCOMPARE(source->keyIndex(), 62);
    // The copies replace the selection, so the next gesture grabs them.
    QCOMPARE(appStatus->selectedNotes.get().size(), 1);
    const auto copyId = appStatus->selectedNotes.get().first();
    QVERIFY(copyId != noteId);
    const auto *copy = singingClip->findNoteById(copyId);
    QVERIFY(copy);
    QCOMPARE(copy->localStart(), 960);
    QCOMPARE(copy->length(), 240);
    QCOMPARE(copy->keyIndex(), 64);
    QCOMPARE(copy->lyric(), source->lyric());
    QVERIFY(sceneNote(copyId));
    QVERIFY(sceneNote(copyId)->isSelected());
    QVERIFY(!sceneNote(noteId)->isSelected());

    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(singingClip->findNoteById(noteId));
    QVERIFY(!singingClip->findNoteById(copyId));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QVERIFY(!historyManager->canUndo());

    // Ctrl arriving mid-drag turns the running move into a copy.
    const auto afterUndo = runtime.documentVersion();
    QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(view->viewport()->mapToGlobal(release)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &move);
    QVERIFY(item->startOffset() != 0);
    QTest::keyPress(view->viewport(), Qt::Key_Control);
    QCOMPARE(item->startOffset(), 0);
    QCOMPARE(item->keyOffset(), 0);
    QCOMPARE(item->scenePos(), originalPosition);
    QCOMPARE(runtime.documentVersion(), afterUndo);
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().rStart, 960);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get().first().keyIndex, 64);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, release);
    QTest::keyRelease(view->viewport(), Qt::Key_Control);
    QCOMPARE(appStatus->selectedNotes.get().size(), 1);
    QVERIFY(appStatus->selectedNotes.get().first() != noteId);
    QCOMPARE(singingClip->findNoteById(noteId)->localStart(), 480);
    QCOMPARE(singingClip->notes().count(), 2);
    QCOMPARE(sceneNoteCount(-1), 0);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
}

void ApplicationGuiTests::ctrlBeforeTheFirstMoveKeepsTheNoteInPlace() {
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto noteId = insertSelectedNote();
    QVERIFY(noteId >= 0);
    view->setEditMode(ClipEditorGlobal::Select);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeContents = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *item = sceneNote(noteId);
    QVERIFY(item);
    const auto originalPosition = item->scenePos();
    const auto press = pointFor(600, 62);
    QVERIFY(view->viewport()->rect().contains(press));

    QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
    // Ctrl arriving before the first move has to replay the press point, not a
    // stale position: the note keeps its place and no stray delta is previewed.
    QTest::keyPress(view->viewport(), Qt::Key_Control);
    for (const auto &preview : appStatus->pianoRollNoteEditPreview.get()) {
        QCOMPARE(preview.rStart, 480);
        QCOMPARE(preview.keyIndex, 62);
    }
    QTest::keyRelease(view->viewport(), Qt::Key_Control);
    QCOMPARE(item->startOffset(), 0);
    QCOMPARE(item->keyOffset(), 0);
    QCOMPARE(item->scenePos(), originalPosition);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);

    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(singingClip->notes().count(), 1);
    QCOMPARE(singingClip->findNoteById(noteId)->localStart(), 480);
    QCOMPARE(singingClip->findNoteById(noteId)->keyIndex(), 62);
    QCOMPARE(sceneNoteCount(-1), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QVERIFY(!historyManager->canUndo());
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
    createPianoRoll();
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
    view->setEditMode(ClipEditorGlobal::Select);
    auto *overlay = view->findChild<InlineTextEditOverlay *>();
    QVERIFY(overlay);
    const auto cancelOnFailure = qScopeGuard([&] {
        if (overlay->isEditing())
            QTest::keyClick(overlay->findChild<QLineEdit *>(), Qt::Key_Escape);
    });
    const auto editFirst = [&] {
        const auto position = pointFor(720, 62);
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        QTRY_VERIFY(overlay->isEditing());
        QVERIFY(sceneNote(first->id())->isEditingLyric());
    };
    historyManager->reset();
    editFirst();
    if (QTest::currentTestFailed())
        return;
    auto *input = overlay->findChild<QLineEdit *>();
    const auto replacement = QStringLiteral("a longer replacement");
    replaceInlineText(input, QStringLiteral("  ") + replacement + QStringLiteral("  "));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(first->lyric(), QStringLiteral("one"));
    QVERIFY(!historyManager->canUndo());
    QTest::keyClick(input, Qt::Key_Return);
    QVERIFY(!overlay->isEditing());
    QCOMPARE(first->lyric(), replacement);
    QCOMPARE(sceneNote(first->id())->lyric(), first->lyric());
    QVERIFY(!sceneNote(first->id())->isEditingLyric());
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
    QTest::keySequence(input, QKeySequence::SelectAll);
    QTest::keyClick(input, Qt::Key_Backspace);
    QVERIFY(input->text().isEmpty());
    QCOMPARE(first->lyric(), replacement);
    QTest::keyClick(input, Qt::Key_Return);
    QVERIFY(!overlay->isEditing());
    QCOMPARE(first->lyric(), QStringLiteral("ah"));
    QCOMPARE(sceneNote(first->id())->lyric(), first->lyric());
    QCOMPARE(runtime.documentVersion().revision, beforeEmptyLyric.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeEmptyLyricModel);
    QCOMPARE(sceneNote(first->id())->lyric(), replacement);
    QCOMPARE(historyManager->nextUndoEntry(), beforeEmptyLyricUndo);

    const auto beforeHover = runtime.documentVersion();
    const auto *beforeHoverUndo = historyManager->nextUndoEntry();
    QVERIFY(view->setViewportScale(0.5, 2.0));
    view->setViewportCenterAt(1920, 62, false);
    QTRY_VERIFY(sceneNote(first->id())->isLyricElided(view->visibleRect()));
    auto *tooltip = view->viewport()->findChild<ToolTip *>();
    QVERIFY(tooltip);
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    TestSupport::hoverWidget(*view->viewport(), pointFor(720, 62));
    QTRY_VERIFY(tooltip->isVisible());
    QTextDocument tooltipText;
    tooltipText.setHtml(tooltip->title());
    QCOMPARE(tooltipText.toPlainText(), first->lyric());
    TestSupport::hoverWidget(*view->viewport(), pointFor(1800, 64));
    QTRY_VERIFY(!tooltip->isVisible());
    QCOMPARE(runtime.documentVersion(), beforeHover);
    QCOMPARE(historyManager->nextUndoEntry(), beforeHoverUndo);
    QVERIFY(view->setViewportScale(1.0, 1.0));
    view->setViewportCenterAt(1920, 60, false);

    editFirst();
    if (QTest::currentTestFailed())
        return;
    replaceInlineText(input, QStringLiteral("first tab"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(input, Qt::Key_Tab);
    QCOMPARE(first->lyric(), QStringLiteral("first tab"));
    QTRY_VERIFY(overlay->isEditing() && input->hasFocus());
    QCOMPARE(input->text(), QStringLiteral("two"));
    QCOMPARE(view->selectedNotesId(), QList<int>{second->id()});
    QVERIFY(sceneNote(second->id())->isEditingLyric());
    replaceInlineText(input, QStringLiteral("second tab"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(input, Qt::Key_Backtab);
    QCOMPARE(second->lyric(), QStringLiteral("second tab"));
    QTRY_VERIFY(overlay->isEditing() && input->hasFocus());
    QCOMPARE(input->text(), QStringLiteral("first tab"));
    QCOMPARE(view->selectedNotesId(), QList<int>{first->id()});
    const auto *beforeCancel = historyManager->nextUndoEntry();
    replaceInlineText(input, QStringLiteral("discarded"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(input, Qt::Key_Escape);
    QVERIFY(!overlay->isEditing());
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
    replaceInlineText(input, QStringLiteral("uncommitted text"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(runtime.notes().removeNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {Automation::NoteId(removedId)}));
    QTRY_VERIFY(!overlay->isEditing());
    QVERIFY(!singingClip->findNoteById(removedId));
    QVERIFY(!sceneNote(removedId));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeRemoval);
    QVERIFY(!overlay->isEditing());
}

void ApplicationGuiTests::inlinePronunciationCommitsAndCancels() {
    createPianoRoll();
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
    view->setEditMode(ClipEditorGlobal::Select);
    auto *overlay = view->findChild<InlineTextEditOverlay *>();
    QVERIFY(overlay);
    const auto cancelOnFailure = qScopeGuard([&] {
        if (overlay->isEditing())
            QTest::keyClick(overlay->findChild<QLineEdit *>(), Qt::Key_Escape);
    });
    const auto editPronunciation = [&] {
        const auto *pronunciation = sceneNote(note->id())->pronunciationView();
        QVERIFY(pronunciation->isVisible());
        const auto position = view->mapFromScene(pronunciation->sceneBoundingRect().center());
        QVERIFY(view->viewport()->rect().contains(position));
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        QTRY_VERIFY(overlay->isEditing());
        QVERIFY(pronunciation->isEditingPronunciation());
    };
    historyManager->reset();
    editPronunciation();
    if (QTest::currentTestFailed())
        return;
    auto *input = overlay->findChild<QLineEdit *>();
    QCOMPARE(input->property("editRole").toString(), QStringLiteral("Pronunciation"));
    replaceInlineText(input, QStringLiteral("  m aa  "));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(note->pronunciation().edited, QStringLiteral("l aa"));
    QTest::keyClick(input, Qt::Key_Return);
    QVERIFY(!overlay->isEditing());
    QCOMPARE(note->pronunciation().edited, QStringLiteral("m aa"));
    QVERIFY(!sceneNote(note->id())->pronunciationView()->isEditingPronunciation());
    const auto *beforeCancel = historyManager->nextUndoEntry();
    QVERIFY(beforeCancel);
    editPronunciation();
    if (QTest::currentTestFailed())
        return;
    replaceInlineText(input, QStringLiteral("discarded"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(input, Qt::Key_Escape);
    QCOMPARE(note->pronunciation().edited, QStringLiteral("m aa"));
    QCOMPARE(historyManager->nextUndoEntry(), beforeCancel);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(note->pronunciation().edited, QStringLiteral("l aa"));
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(note->pronunciation().edited, QStringLiteral("m aa"));
}

void ApplicationGuiTests::resizingANotePreviewsAndCommitsItsBoundary_data() {
    QTest::addColumn<bool>("leftEdge");
    QTest::addColumn<bool>("cancel");
    QTest::addColumn<bool>("joint");
    QTest::newRow("extend-right") << false << false << false;
    QTest::newRow("extend-left") << true << false << false;
    QTest::newRow("cancel-left") << true << true << false;
    QTest::newRow("joint-right") << false << false << true;
    QTest::newRow("joint-left") << true << false << true;
    QTest::newRow("joint-cancel") << true << true << true;
}

void ApplicationGuiTests::resizingANotePreviewsAndCommitsItsBoundary() {
    QFETCH(bool, leftEdge);
    QFETCH(bool, cancel);
    QFETCH(bool, joint);
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    const auto id = insertSelectedNote();
    QVERIFY(id >= 0);
    auto &runtime = *context->m_coreRuntime;
    const Note *neighbor = nullptr;
    if (joint) {
        Automation::NoteDraftDto draft;
        draft.localStart = leftEdge ? 0 : 720;
        draft.length = 480;
        draft.keyIndex = 64;
        draft.lyric = QStringLiteral("world");
        draft.language = QStringLiteral("eng");
        const auto inserted = runtime.notes().insertNotes(
            commandContext(), Automation::ClipId(singingClip->id()), {draft});
        QVERIFY(inserted && !inserted.get().affectedObjects.isEmpty());
        neighbor = singingClip->findNoteById(inserted.get().affectedObjects.first().value);
        QVERIFY(neighbor);
        QVERIFY(sceneNote(neighbor->id()));
    }
    view->setEditMode(ClipEditorGlobal::Select);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeProject = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *note = singingClip->findNoteById(id);
    const auto *item = sceneNote(id);
    QVERIFY(note);
    QVERIFY(item);
    const auto bounds = item->sceneBoundingRect();
    const auto press = view->mapFromScene(
        QPointF(leftEdge ? bounds.left() + 2 : bounds.right() - 2, bounds.center().y()));
    const auto delta = view->tickToSceneX(240) - view->tickToSceneX(0);
    const auto release = press + QPoint(qRound(leftEdge ? -delta : delta), 0);
    QVERIFY(view->viewport()->rect().contains(press));
    QVERIFY(view->viewport()->rect().contains(release));
    QTest::mousePress(view->viewport(), Qt::LeftButton, joint ? Qt::ShiftModifier : Qt::NoModifier,
                      press);
    const auto releaseOnFailure = qScopeGuard([&] {
        if (editSessionManager->hasActiveTransaction()) {
            QTest::keyClick(view.get(), Qt::Key_Escape);
            QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, release);
        }
    });
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(view->viewport()->mapToGlobal(release)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &move);
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), joint ? 2 : 1);
    const auto previews = appStatus->pianoRollNoteEditPreview.get();
    const auto previewFor = [&](int noteId) {
        for (const auto &preview : previews)
            if (preview.id == noteId)
                return preview;
        return AppStatus::NoteEditPreview{};
    };
    const auto preview = previewFor(id);
    const auto expectedStart = leftEdge ? 240 : 480;
    QCOMPARE(preview.id, id);
    QCOMPARE(preview.rStart, expectedStart);
    QCOMPARE(preview.length, 480);
    QCOMPARE(preview.keyIndex, 62);
    if (neighbor) {
        const auto neighborPreview = previewFor(neighbor->id());
        QCOMPARE(neighborPreview.id, neighbor->id());
        QCOMPARE(neighborPreview.rStart, leftEdge ? 0 : 960);
        QCOMPARE(neighborPreview.length, 240);
        QCOMPARE(neighborPreview.keyIndex, 64);
        QCOMPARE(neighbor->localStart(), leftEdge ? 0 : 720);
        QCOMPARE(neighbor->length(), 480);
    }
    QCOMPARE(note->length(), 240);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeProject);
    QVERIFY(!historyManager->canUndo());
    if (cancel)
        QTest::keyClick(view.get(), Qt::Key_Escape);
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    if (cancel) {
        QCOMPARE(note->localStart(), 480);
        QCOMPARE(note->length(), 240);
        QCOMPARE(sceneNote(id)->length(), 240);
        if (neighbor) {
            QCOMPARE(sceneNote(neighbor->id())->rStart(), leftEdge ? 0 : 720);
            QCOMPARE(sceneNote(neighbor->id())->length(), 480);
        }
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeProject);
        QVERIFY(!historyManager->canUndo());
        return;
    }
    QCOMPARE(note->localStart(), expectedStart);
    QCOMPARE(note->length(), 480);
    QCOMPARE(note->keyIndex(), 62);
    QCOMPARE(sceneNote(id)->length(), 480);
    if (neighbor) {
        QCOMPARE(neighbor->localStart(), leftEdge ? 0 : 960);
        QCOMPARE(neighbor->length(), 240);
        QCOMPARE(sceneNote(neighbor->id())->rStart(), neighbor->localStart());
        QCOMPARE(sceneNote(neighbor->id())->length(), neighbor->length());
    }
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    const auto committedProject = TestSupport::projectSnapshot(*context->m_appModel);
    historyManager->undo();
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeProject);
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->length(), 240);
    QCOMPARE(sceneNote(id)->length(), 240);
    if (neighbor) {
        QCOMPARE(sceneNote(neighbor->id())->rStart(), leftEdge ? 0 : 720);
        QCOMPARE(sceneNote(neighbor->id())->length(), 480);
    }
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), committedProject);
    QCOMPARE(note->localStart(), expectedStart);
    QCOMPARE(note->length(), 480);
    QCOMPARE(sceneNote(id)->length(), 480);
    if (neighbor) {
        QCOMPARE(sceneNote(neighbor->id())->rStart(), leftEdge ? 0 : 960);
        QCOMPARE(sceneNote(neighbor->id())->length(), 240);
    }
}

QPoint ApplicationGuiTests::pointFor(int tick, int key) const {
    return view->mapFromScene(QPointF(
        view->tickToSceneX(tick),
        PianoRollCoord::keyIndexToCenterY(key, ClipEditorGlobal::noteHeight * view->scaleY())));
}

int ApplicationGuiTests::sceneNoteCount(int id) const {
    int count = 0;
    for (const auto *item : scene->items()) {
        const auto *note = dynamic_cast<const NoteView *>(item);
        if (note && note->id() == id)
            ++count;
    }
    return count;
}

const NoteView *ApplicationGuiTests::sceneNote(int id) const {
    for (const auto *item : scene->items()) {
        const auto *note = dynamic_cast<const NoteView *>(item);
        if (note && note->id() == id)
            return note;
    }
    return nullptr;
}
