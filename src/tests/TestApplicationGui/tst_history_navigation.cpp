#include "tst_application_gui.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/PanelControls.h"
#include "../TestSupport/MainWindowFixture.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Controller/ClipController.h"
#include "Controller/UndoRedoController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "Controller/EditorViewController.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorCanvas.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/MainWindow.h"
#include "UI/Utils/QuickMenu.h"

#include <lite/History/HistoryManager.h>
#include <lite/History/ActionSequence.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QGuiApplication>
#include <QAction>
#include <QClipboard>
#include <QCursor>
#include <QMouseEvent>
#include <QPointer>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSignalSpy>
#include <QQuickItem>
#include "../TestSupport/MainMenuControls.h"
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>
#include <QtTest/QTest>

#include <cmath>

using TestSupport::MainWindowFixture;

void ApplicationGuiTests::undoShortcutRevealsTheTrackEditBeforeChangingIt_data() {
    QTest::addColumn<bool>("hiddenPanel");
    QTest::addColumn<bool>("removedClip");
    QTest::newRow("offscreen-clip") << false << false;
    QTest::newRow("hidden-track-panel") << true << false;
    QTest::newRow("deleted-long-clip") << false << true;
}

void ApplicationGuiTests::undoShortcutRevealsTheTrackEditBeforeChangingIt() {
    QFETCH(bool, hiddenPanel);
    QFETCH(bool, removedClip);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *tracks = window.tracks();
    auto *canvas = window.tracks()->canvas();
    auto *editor = window.editor()->clipEditorView();
    QVERIFY(tracks && canvas && editor);
    editor->onActiveClipChanged(singingClip->id());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *piano = editor->pianoRollView()->canvas();
    QTRY_VERIFY(editor->hasActiveSingingClip() && piano && piano->isVisible());
    QVERIFY(window.setTrackPanelScale(1.0, 1.0));
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    auto &runtime = *context->m_coreRuntime;
    const auto clipId = Automation::ClipId(singingClip->id());
    if (removedClip) {
        QVERIFY(runtime.project().patchClipProperties(
            commandContext(), {.id = clipId, .start = 24000, .length = 38400, .clipLen = 38400}));
    }
    historyManager->reset();
    const auto beforeEdit = TestSupport::projectSnapshot(*context->m_appModel);
    if (removedClip) {
        QVERIFY(runtime.project().removeClips(commandContext(), {clipId}));
        QVERIFY(!context->m_appModel->findClipById(clipId.value()));
        QVERIFY(!TestSupport::trackClip(*tracks, clipId.value()));
        QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::TrackPanel));
    } else {
        QVERIFY(runtime.project().moveClips(commandContext(), {
                                                                  {clipId, trackId, 24000}
        }));
    }
    const auto edited = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *entry = historyManager->nextUndoEntry();
    QVERIFY(entry && entry->focusTransition());
    const auto focus = *entry->focusTransition();
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    if (hiddenPanel)
        QVERIFY(window.setEditorPanelVisibility(false, true));
    QTRY_COMPARE(window.focusVisibility(focus.after),
                 hiddenPanel ? HistoryFocusVisibility::ContextSwitchRequired
                             : HistoryFocusVisibility::ScrollRequired);
    const auto initialView = canvas->viewState();
    const auto beforeUndo = runtime.documentVersion();
    QVERIFY(runtime.windowId());
    auto *menuBar = window.menuView();
    QVERIFY(menuBar);
    QAction *undoAction = nullptr;
    for (auto *menuAction : menuBar->actions()) {
        if (auto *menu = QuickMenu::fromAction(menuAction)) {
            for (auto *action : menu->actions()) {
                if (action->shortcut() == QKeySequence(QStringLiteral("Ctrl+Z")))
                    undoAction = action;
            }
        }
    }
    QVERIFY(undoAction && undoAction->isEnabled());
    QSignalSpy undoTriggered(undoAction, &QAction::triggered);
    QSignalSpy navigation(undoRedoController, &UndoRedoController::focusNavigationRequested);
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    QTest::keySequence(&window, QKeySequence(QStringLiteral("Ctrl+Z")));
    QCOMPARE(undoTriggered.size(), 1);
    QCOMPARE(singingClip->start(), 24000);
    QCOMPARE(navigation.size(), 1);
    QVERIFY(!appStatus->trackPanelCollapsed);
    QCOMPARE(singingClip->start(), 24000);
    QCOMPARE(runtime.documentVersion(), beforeUndo);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), edited);
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::Visible);
    QCOMPARE(canvas->scaleX(), initialView.horizontalScale);
    QCOMPARE(canvas->scaleY(), initialView.verticalScale);
    auto item = TestSupport::trackClip(*tracks, singingClip->id());
    if (removedClip) {
        QVERIFY(!item && !context->m_appModel->findClipById(clipId.value()));
        QTRY_VERIFY(canvas->endTick() > focus.after.tickStart);
        QVERIFY(canvas->startTick() < focus.after.tickStart);
        QVERIFY(canvas->endTick() < focus.after.tickEnd);
    } else {
        QVERIFY(item);
        QVERIFY(canvas->logicalVisibleRect().intersects(item->sceneBounds()));
    }
    auto *workspace = &window;
    QTRY_VERIFY(workspace->tracksHaveFocus());
    QTest::keySequence(workspace, QKeySequence(QStringLiteral("Ctrl+Z")));
    QCOMPARE(context->m_appModel->findClipById(clipId.value()), singingClip);
    QCOMPARE(singingClip->start(), removedClip ? 24000 : 0);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeEdit);
    QCOMPARE(navigation.size(), 1);
    QCOMPARE(runtime.documentVersion().revision, beforeUndo.revision + 1);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    QTRY_COMPARE(window.focusVisibility(focus.before), HistoryFocusVisibility::Visible);
    const auto restoredItem = TestSupport::trackClip(*tracks, clipId.value());
    QVERIFY(restoredItem);
    QVERIFY(canvas->logicalVisibleRect().intersects(restoredItem->sceneBounds()));
    QCOMPARE(canvas->scaleX(), initialView.horizontalScale);
    QCOMPARE(canvas->scaleY(), initialView.verticalScale);
    QTest::keySequence(workspace, QKeySequence(QStringLiteral("Ctrl+Y")));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), edited);
    QCOMPARE(context->m_appModel->findClipById(clipId.value()) == nullptr, removedClip);
    QCOMPARE(singingClip->start(), 24000);
    QCOMPARE(navigation.size(), 1);
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::Visible);
    QCOMPARE(canvas->scaleX(), initialView.horizontalScale);
    QCOMPARE(canvas->scaleY(), initialView.verticalScale);
    QVERIFY(historyManager->canUndo());
    QVERIFY(!historyManager->canRedo());
}

void ApplicationGuiTests::undoAndRedoIgnoreEmptySpaceBetweenClips() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto &runtime = *context->m_coreRuntime;
    auto *canvas = window.tracks()->canvas();
    Automation::ClipDraftDto draft;
    draft.type = Automation::ClipDraftDto::Type::Singing;
    draft.properties.start = 24000;
    draft.properties.length = 38400;
    draft.properties.clipLen = 38400;
    const auto inserted = runtime.project().insertClips(commandContext(), {{trackId, draft}});
    QVERIFY(inserted && !inserted.get().affectedObjects.isEmpty());
    const auto second = Automation::ClipId(inserted.get().affectedObjects.first().value);
    historyManager->reset();
    QVERIFY(runtime.project().removeClips(commandContext(),
                                          {Automation::ClipId(singingClip->id()), second}));
    QVERIFY(window.setTrackPanelScale(4.0, 1.0));
    QVERIFY(window.centerTrackPanelAt(18000, 0));
    QVERIFY(canvas->startTick() > 3840 && canvas->endTick() < draft.properties.start);
    const auto before = runtime.documentVersion();
    QSignalSpy navigation(undoRedoController, &UndoRedoController::focusNavigationRequested);
    undoRedoController->requestUndo();
    QCOMPARE(navigation.size(), 1);
    QCOMPARE(runtime.documentVersion(), before);
    const auto destination = canvas->logicalVisibleRect();
    undoRedoController->requestUndo();
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QCOMPARE(canvas->logicalVisibleRect(), destination);
    QVERIFY(canvas->startTick() < draft.properties.start);
    QVERIFY(canvas->endTick() > draft.properties.start);
    QCOMPARE(canvas->scaleX(), 4.0);

    // A single visible slice of the long clip is enough for either direction.
    QVERIFY(window.centerTrackPanelAt(36000, 0));
    const auto inside = canvas->viewState();
    undoRedoController->requestRedo();
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);
    QCOMPARE(canvas->viewState(), inside);
    undoRedoController->requestUndo();
    QCOMPARE(runtime.documentVersion().revision, before.revision + 3);
    QCOMPARE(canvas->viewState(), inside);
    QCOMPARE(navigation.size(), 1);
}

void ApplicationGuiTests::undoShortcutRevealsThePianoEditBeforeChangingIt_data() {
    QTest::addColumn<bool>("removesNote");
    QTest::addColumn<bool>("wideSelection");
    QTest::newRow("moved-note") << false << false;
    QTest::newRow("removed-note") << true << false;
    QTest::newRow("selection-exceeds-viewport") << false << true;
    QTest::newRow("gap-between-deleted-notes") << true << true;
}

void ApplicationGuiTests::undoShortcutRevealsThePianoEditBeforeChangingIt() {
    QFETCH(bool, removesNote);
    QFETCH(bool, wideSelection);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    Automation::NoteDraftDto draft;
    draft.localStart = 480;
    draft.length = 240;
    draft.keyIndex = removesNote ? 127 : 60;
    draft.lyric = QStringLiteral("la");
    const auto clipId = Automation::ClipId(singingClip->id());
    QVERIFY(runtime.project().moveClips(commandContext(), {
                                                              {clipId, trackId, 4800}
    }));
    QVERIFY(runtime.notes().insertNotes(commandContext(), clipId, {draft}));
    QCOMPARE(singingClip->notes().count(), 1);
    const auto noteId = (*singingClip->notes().begin())->id();
    QList<Automation::NoteId> editedIds{Automation::NoteId(noteId)};
    const bool inGap = wideSelection && removesNote;
    const int companionStart = inGap ? 12000 : 2000;
    if (wideSelection) {
        auto companion = draft;
        companion.localStart = companionStart;
        companion.length = 1600;
        companion.keyIndex = inGap ? draft.keyIndex : 58;
        const auto inserted = runtime.notes().insertNotes(commandContext(), clipId, {companion});
        QVERIFY(inserted);
        QCOMPARE(inserted.get().affectedObjects.size(), 1);
        QCOMPARE(singingClip->notes().count(), 2);
        editedIds.append(Automation::NoteId(inserted.get().affectedObjects.first().value));
    }
    auto &window = *host.window;
    auto *editor = window.editor()->clipEditorView();
    QVERIFY(editor);
    editor->onActiveClipChanged(singingClip->id());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *piano = editor->pianoRollView()->canvas();
    QVERIFY(piano);
    QTRY_VERIFY(editor->hasActiveSingingClip() && piano && piano->isVisible());
    QVERIFY(window.setPianoRollScale(1.0, 1.0));
    QVERIFY(window.centerPianoRollAt(1920, 60));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto originalContent = TestSupport::projectSnapshot(*context->m_appModel);
    if (removesNote) {
        QVERIFY(runtime.notes().removeNotes(commandContext(), clipId, editedIds));
    } else {
        QVERIFY(runtime.notes().moveNotes(commandContext(), clipId, editedIds, 0, 67));
    }
    const auto editedContent = TestSupport::projectSnapshot(*context->m_appModel);
    const auto hasEditedState = [&] {
        const auto *current = singingClip->findNoteById(noteId);
        return removesNote ? current == nullptr : current && current->keyIndex() == 127;
    };
    const auto *entry = historyManager->nextUndoEntry();
    QVERIFY(entry && entry->focusTransition());
    const auto focus = *entry->focusTransition();
    if (wideSelection)
        QVERIFY(window.setPianoRollScale(5.0, 8.0));
    if (inGap) {
        QVERIFY(window.centerPianoRollAt(singingClip->start() + 10000, draft.keyIndex));
        QVERIFY(piano->startTick() > singingClip->start() + draft.localStart + draft.length);
        QVERIFY(piano->endTick() < singingClip->start() + companionStart);
    } else {
        QVERIFY(window.centerPianoRollAt(1920, 60));
    }
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::ScrollRequired);
    const auto viewportBeforeReveal = window.captureEditorViewState().pianoRoll;
    const auto beforeUndo = runtime.documentVersion();
    QSignalSpy navigation(undoRedoController, &UndoRedoController::focusNavigationRequested);
    auto *input = piano->window();
    QVERIFY(input);
    QTRY_COMPARE(QGuiApplication::focusWindow(), input);
    QVERIFY(hasEditedState());
    QTest::keySequence(input, QKeySequence(QStringLiteral("Ctrl+Z")));
    QVERIFY(hasEditedState());
    QCOMPARE(navigation.size(), 1);
    QCOMPARE(runtime.documentVersion(), beforeUndo);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), editedContent);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::Visible);
    QCOMPARE(piano->scaleX(), viewportBeforeReveal.horizontalScale);
    QCOMPARE(piano->scaleY(), viewportBeforeReveal.verticalScale);
    if (wideSelection && !removesNote)
        QCOMPARE(singingClip->findNoteById(editedIds.last().value())->keyIndex(), 125);
    QTRY_VERIFY(piano->hasActiveFocus());
    QTest::keySequence(input, QKeySequence(QStringLiteral("Ctrl+Z")));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalContent);
    QCOMPARE(navigation.size(), 1);
    QVERIFY(!historyManager->canUndo());
    QTRY_COMPARE(window.focusVisibility(focus.before), HistoryFocusVisibility::Visible);
    QCOMPARE(piano->scaleX(), viewportBeforeReveal.horizontalScale);
    QCOMPARE(piano->scaleY(), viewportBeforeReveal.verticalScale);
    const auto restoredView = piano->viewState();
    if (inGap) {
        QVERIFY(piano->startTick() < singingClip->start() + companionStart);
        QVERIFY(piano->endTick() > singingClip->start() + companionStart);
        QCOMPARE(restoredView.centerKeyIndex, viewportBeforeReveal.centerKeyIndex);
    }
    QTest::keySequence(input, QKeySequence(QStringLiteral("Ctrl+Y")));
    QVERIFY(hasEditedState());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), editedContent);
    QCOMPARE(navigation.size(), 1);
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::Visible);
    QCOMPARE(piano->scaleX(), viewportBeforeReveal.horizontalScale);
    QCOMPARE(piano->scaleY(), viewportBeforeReveal.verticalScale);
    if (inGap)
        QCOMPARE(piano->viewState(), restoredView);
    QVERIFY(!historyManager->canRedo());
}
