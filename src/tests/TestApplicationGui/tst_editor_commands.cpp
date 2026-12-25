#include "tst_application_gui.h"
#include "MainWindowInputs.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickClipToolbar.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Controller/ClipController.h"
#include "Controller/UndoRedoController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "UI/Dialogs/Note/QuantizeDialog.h"
#include "UI/Dialogs/Search/SearchDialog.h"
#include "UI/Dialogs/Extractor/ExtractPitchParamDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "Controller/EditorViewController.h"
#include "Interface/EditorInteraction.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorCanvas.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/SpeakerMixEditorView.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/MainWindow.h"
#include "UI/Utils/QuickMenu.h"

#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/History/HistoryManager.h>
#include <lite/History/ActionSequence.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QGuiApplication>
#include <QAccessible>
#include <QAction>
#include <QFile>
#include <QClipboard>
#include <QCursor>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSignalSpy>
#include <QQuickItem>
#include <QQmlProperty>
#include "../TestSupport/MainMenuControls.h"
#include <QQuickView>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>
#include <QScreen>
#include <QtTest/QTest>

#include <cmath>

using TestSupport::MainWindowFixture;
using TestSupport::activateMainMenuAction;
using TestSupport::openMainMenu;
using TestSupport::replaceInlineText;

void ApplicationGuiTests::mainMenuQuantizationUsesTheChosenScopeAndOptions_data() {
    QTest::addColumn<bool>("selectFirst");
    QTest::addColumn<bool>("quantizeStart");
    QTest::addColumn<bool>("accept");
    QTest::newRow("selected-starts") << true << true << true;
    QTest::newRow("all-lengths") << false << false << true;
    QTest::newRow("cancel") << true << true << false;
}

void ApplicationGuiTests::mainMenuQuantizationUsesTheChosenScopeAndOptions() {
    QFETCH(bool, selectFirst);
    QFETCH(bool, quantizeStart);
    QFETCH(bool, accept);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    Automation::NoteDraftDto first;
    first.localStart = 73;
    first.length = 170;
    first.keyIndex = 60;
    first.lyric = QStringLiteral("first");
    first.language = QStringLiteral("eng");
    auto second = first;
    second.localStart = 650;
    second.length = 190;
    second.keyIndex = 64;
    second.lyric = QStringLiteral("second");
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {first, second}));
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 2);
    auto &window = *host.window;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *editor = window.editor()->clipEditorView();
    QVERIFY(editor);
    editor->onActiveClipChanged(singingClip->id());
    auto *canvas = editor->pianoRollView()->canvas();
    QVERIFY(canvas && canvas->isVisible());
    QVERIFY(window.setPianoRollScale(1.0, 1.0));
    QVERIFY(window.centerPianoRollAt(1920, 62));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    auto *surface = canvas->window();
    QVERIFY(surface && surface->isVisible());
    canvas->setEditMode(ClipEditorGlobal::Select);
    if (selectFirst) {
        const auto position = TestSupport::pianoPoint(*canvas, singingClip->start() + 150, 60);
        QVERIFY(canvas->contains(position));
        QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier,
                          canvas->mapToScene(position).toPoint());
    }
    QCOMPARE(appStatus->selectedNotes.get(),
             selectFirst ? QList<int>{notes.first()->id()} : QList<int>{});
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    bool answered = false;
    TestSupport::ModalDialogResponse<QuantizeDialog> response([&](QuantizeDialog &shown) {
        auto *dialog = &shown;
        QVERIFY(QTest::qWaitForWindowFocused(dialog));
        const auto *strip = window.menuView()->quickStrip();
        for (const auto *heading : strip->childItems())
            QVERIFY(!heading->property("highlighted").toBool());
        auto *form = dialog->formItem();
        QVERIFY(form);
        const auto control = [form](const char *name) {
            return form->findChild<QQuickItem *>(QLatin1StringView(name));
        };
        auto *grid = control("quantizeGrid");
        auto *start = control("quantizeStart");
        auto *length = control("quantizeLength");
        QVERIFY(grid && start && length);
        QCOMPARE(grid->property("displayText").toString(), QStringLiteral("1/16"));
        grid->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(dialog, Qt::Key_Up);
        QCOMPARE(grid->property("displayText").toString(), QStringLiteral("1/8"));
        QVERIFY(dialog->quantizeStart() && dialog->quantizeLength());
        auto *unchecked = quantizeStart ? length : start;
        QTRY_VERIFY(form->contains(unchecked->mapToItem(form, unchecked->boundingRect().center())));
        unchecked->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(dialog, Qt::Key_Space);
        QCOMPARE(dialog->quantizeStart(), quantizeStart);
        QCOMPARE(dialog->quantizeLength(), !quantizeStart);
        QCOMPARE(runtime.documentVersion(), before);
        answered = true;
        auto label = accept ? OKCancelDialog::tr("&OK") : OKCancelDialog::tr("&Cancel");
        QVERIFY(TestSupport::clickDialogButton(*dialog, label.remove(u'&')));
    });
    activateMainMenuAction(window, "Quantize...");
    if (QTest::currentTestFailed())
        return;
    QVERIFY(answered);
    if (accept) {
        QCOMPARE(notes.first()->localStart(), quantizeStart ? 0 : first.localStart);
        QCOMPARE(notes.first()->length(), quantizeStart ? first.length : 240);
        QCOMPARE(notes.last()->localStart(), second.localStart);
        QCOMPARE(notes.last()->length(), selectFirst ? second.length : 240);
        QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        QVERIFY(runtime.history().undo(commandContext()));
    } else {
        QCOMPARE(runtime.documentVersion(), before);
    }
    QCOMPARE(notes.first()->localStart(), first.localStart);
    QCOMPARE(notes.first()->length(), first.length);
    QCOMPARE(notes.last()->localStart(), second.localStart);
    QCOMPARE(notes.last()->length(), second.length);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::mainMenuPitchSourceCancellationKeepsDocument() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    const auto path = dataRoot.filePath(QStringLiteral("menu-pitch-source.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.125f)));
    auto &runtime = *context->m_coreRuntime;
    Automation::ClipDraftDto audio;
    audio.type = Automation::ClipDraftDto::Type::Audio;
    audio.properties.name = QStringLiteral("Pitch source");
    audio.properties.length = 120;
    audio.properties.clipLen = 120;
    audio.audioPath = path;
    const auto inserted =
        runtime.project().insertClips(commandContext(), {
                                                            {.trackId = trackId, .clip = audio}
    });
    QVERIFY(inserted);
    QVERIFY(!inserted.get().affectedObjects.isEmpty());
    const auto sourceId = inserted.get().affectedObjects.first().value;
    auto *sourceClip = qobject_cast<AudioClip *>(context->m_appModel->findClipById(sourceId));
    QVERIFY(sourceClip);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    QCOMPARE(sourceClip->audioInfo().frames, 4800);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto tasksBefore = runtime.automationTasks().list(before.documentId);
    const auto *undoBefore = historyManager->nextUndoEntry();
    bool answered = false;
    TestSupport::ModalDialogResponse<ExtractPitchParamDialog> response([&](ExtractPitchParamDialog &shown) {
        auto *dialog = &shown;
        QCOMPARE(dialog->transientParent(), host.window.get());
        auto *form = dialog->formItem();
        QVERIFY(form);
        QQuickItem *row = nullptr;
        QTRY_VERIFY(row = TestSupport::findQuickItem(form, [&](QQuickItem *item) {
            return item->property("modelData").toString().contains(sourceClip->path());
        }));
        QTest::mouseClick(dialog, Qt::LeftButton, {},
                          row->mapToScene(QPointF(16, row->height() / 2)).toPoint());
        QCOMPARE(dialog->selectedClipId, sourceId);
        QTest::keyClick(dialog, Qt::Key_Escape);
        QCOMPARE(dialog->result(), QuickFormDialog::Rejected);
        QCOMPARE(dialog->selectedClipId, -1);
        answered = true;
    });
    activateMainMenuAction(*host.window, "Extract pitch parameter...");
    if (QTest::currentTestFailed())
        return;
    QVERIFY(answered);
    QCOMPARE(runtime.automationTasks().list(before.documentId), tasksBefore);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(historyManager->nextUndoEntry(), undoBefore);
}

void ApplicationGuiTests::pianoEditControlsFollowTheVisibleSelectionAndUndo() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    Automation::NoteDraftDto first;
    first.localStart = 480;
    first.length = 480;
    first.keyIndex = 60;
    first.lyric = QStringLiteral("first");
    auto second = first;
    second.localStart = 1200;
    second.keyIndex = 64;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {first, second}));
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 2);
    auto &window = *host.window;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *editor = window.editor()->clipEditorView();
    QVERIFY(editor);
    editor->onActiveClipChanged(singingClip->id());
    auto *piano = editor->pianoRollView()->canvas();
    QVERIFY(piano);
    QTRY_VERIFY(editor->hasActiveSingingClip() && piano && piano->isVisible());
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    activateMainMenuAction(window, "Select &all");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(appStatus->selectedNotes.get().size(), 2);
    QVERIFY(appStatus->selectedNotes.get().contains(notes.first()->id()));
    QVERIFY(appStatus->selectedNotes.get().contains(notes.last()->id()));
    QCOMPARE(runtime.documentVersion(), before);
    activateMainMenuAction(window, "Move an octave up");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(notes.first()->keyIndex(), 72);
    QCOMPARE(notes.last()->keyIndex(), 76);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    activateMainMenuAction(window, "Move an octave down");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(notes.first()->keyIndex(), first.keyIndex);
    QCOMPARE(notes.last()->keyIndex(), second.keyIndex);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(notes.first()->keyIndex(), 72);
    QCOMPARE(notes.last()->keyIndex(), 76);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(notes.first()->keyIndex(), first.keyIndex);
    QCOMPARE(notes.last()->keyIndex(), second.keyIndex);
    QVERIFY(!historyManager->canUndo());

    auto *toolbar = editor->toolbarView();
    auto *surface = piano->window();
    QVERIFY(toolbar && surface && surface->isVisible());
    auto *quantize = TestSupport::ClipBar::control(*toolbar, "cbPianoRollQuantize");
    QVERIFY(quantize);
    const auto originalQuantize = int(appStatus->pianoRollQuantize);
    const auto originalQuantizeEnabled = bool(appStatus->pianoRollQuantizeEnabled);
    const auto restoreQuantize = qScopeGuard([&] {
        editorViewController->setPianoRollQuantize(originalQuantize, originalQuantizeEnabled);
    });
    const auto beforeTools = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    auto *choice = TestSupport::findQuickItem(quantize, [](const QQuickItem *item) {
        return item->property("popup").value<QObject *>() != nullptr;
    });
    QVERIFY(choice);
    auto *popup = choice->property("popup").value<QObject *>();
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    const bool nativePopup = QGuiApplication::platformName() != QStringLiteral("offscreen");
    for (const int index : {1, 0}) {
        window.requestActivate();
        QTRY_VERIFY(window.isActive());
        if (quantize->property("overflow").toBool() && !quantize->isVisible()) {
            auto *more = quantize->property("group").value<QQuickItem *>();
            QVERIFY(more && more->isVisible());
            TestSupport::ClipBar::click(*toolbar, more);
        }
        QTRY_VERIFY(choice->isVisible() && choice->isEnabled() && choice->window());
        auto *choiceWindow = choice->window();
        if (nativePopup) {
            const auto point = choice->mapToScene(choice->boundingRect().center()).toPoint();
            QVERIFY(QRect(QPoint(), choiceWindow->size()).contains(point));
            QTest::mouseMove(choiceWindow, point);
            QTest::mouseClick(choiceWindow, Qt::LeftButton, Qt::NoModifier, point);
            QTRY_VERIFY(popup->property("visible").toBool() && choices->window());
            QQuickItem *option = nullptr;
            QTRY_VERIFY(QMetaObject::invokeMethod(choices, "itemAtIndex",
                                                qReturnArg(option), index) &&
                        option && option->window() && option->isVisible() && option->isEnabled());
            QTest::mouseClick(option->window(), Qt::LeftButton, Qt::NoModifier,
                              option->mapToScene(option->boundingRect().center()).toPoint());
            QTRY_VERIFY(!popup->property("visible").toBool());
        } else {
            // Offscreen gives the native popup focus and Qt closes the combo on focus loss.
            choice->forceActiveFocus(Qt::TabFocusReason);
            QTRY_COMPARE(choiceWindow->activeFocusItem(), choice);
            QTest::keyClick(choiceWindow, index == 0 ? Qt::Key_Home : Qt::Key_End);
        }
        QTRY_COMPARE(bool(appStatus->pianoRollQuantizeEnabled), index != 0);
    }
    QVERIFY(window.centerPianoRollAt(singingClip->start() + 720, 60));
    const auto clickTool = [&](const char *name, const ClipEditorGlobal::PianoRollEditMode mode) {
        auto *button = TestSupport::ClipBar::control(*toolbar, name);
        QVERIFY(button && button->isVisible() && button->isEnabled());
        TestSupport::ClipBar::click(*toolbar, button);
        QVERIFY(button->property("checked").toBool());
        QCOMPARE(toolbar->editMode(), mode);
    };
    const auto notePoint = [&](const int id) {
        const auto *note = singingClip->findNoteById(id);
        return note ? TestSupport::pianoPoint(*piano, singingClip->start() + note->localStart() +
                                                        note->length() * 0.5, note->keyIndex())
                    : QPoint(-1, -1);
    };
    clickTool("btnArrow", ClipEditorGlobal::Select);
    if (QTest::currentTestFailed())
        return;
    const auto firstId = notes.first()->id();
    const auto firstPoint = notePoint(firstId);
    QVERIFY(piano->contains(firstPoint));
    const auto firstScenePoint = piano->mapToScene(firstPoint).toPoint();
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier, firstScenePoint);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{firstId});
    QCOMPARE(runtime.documentVersion(), beforeTools);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    clickTool("btnNoteSplit", ClipEditorGlobal::SplitNote);
    if (QTest::currentTestFailed())
        return;
    QTest::mouseMove(surface, firstScenePoint);
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier, firstScenePoint);
    QCOMPARE(singingClip->notes().count(), 3);
    int splitId = -1;
    for (const auto *note : singingClip->notes()) {
        if (note->id() != firstId && note->id() != notes.last()->id())
            splitId = note->id();
    }
    QVERIFY(splitId >= 0);
    const auto *left = singingClip->findNoteById(firstId);
    const auto *right = singingClip->findNoteById(splitId);
    QVERIFY(left && right);
    QVERIFY(left->length() > 0 && right->length() > 0);
    QCOMPARE(left->localStart(), first.localStart);
    QCOMPARE(right->localStart(), left->localStart() + left->length());
    QCOMPARE(left->length() + right->length(), first.length);
    QCOMPARE(notes.last()->localStart(), second.localStart);
    QCOMPARE(notes.last()->length(), second.length);
    QCOMPARE(notes.last()->keyIndex(), second.keyIndex);
    QCOMPARE(runtime.documentVersion().revision, beforeTools.revision + 1);
    const auto afterSplit = TestSupport::projectSnapshot(*context->m_appModel);
    clickTool("btnNoteEraser", ClipEditorGlobal::EraseNote);
    if (QTest::currentTestFailed())
        return;
    const auto rightPoint = notePoint(splitId);
    QVERIFY(piano->contains(rightPoint));
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier,
                      piano->mapToScene(rightPoint).toPoint());
    QVERIFY(!singingClip->findNoteById(splitId));
    QCOMPARE(singingClip->notes().count(), 2);
    QVERIFY(singingClip->findNoteById(firstId));
    clickTool("btnArrow", ClipEditorGlobal::Select);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion().revision, beforeTools.revision + 2);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), afterSplit);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackEditInputsFollowTheFocusedPanelAndUndo_data() {
    QTest::addColumn<bool>("useMenu");
    QTest::newRow("keyboard") << false;
    QTest::newRow("main-menu") << true;
}

void ApplicationGuiTests::trackEditInputsFollowTheFocusedPanelAndUndo() {
    QFETCH(bool, useMenu);
    auto &runtime = *context->m_coreRuntime;
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(
        runtime.project().insertTrack(commandContext(), context->m_appModel->tracks().size(), {}));
    const auto previousTrackIndex = context->m_appModel->tracks().size() - 1;
    trackController->setSelectedTrackIndex(previousTrackIndex);
    QCOMPARE(appStatus->selectedTrackIndex.get(), previousTrackIndex);
    const auto previousClipId = (*context->m_appModel->tracks().first()->clips().begin())->id();
    trackController->setSelectedClips({previousClipId});
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{previousClipId});
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    QCOMPARE(appStatus->selectedTrackIndex.get(), -1);
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *trackWorkspace = &window;
    QVERIFY(trackWorkspace);
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::TrackPanel));
    auto *track = context->m_appModel->findTrackById(trackId.value());
    QVERIFY(track);
    const auto originalId = singingClip->id();
    const auto originalLength = singingClip->length();
    if (useMenu) {
        auto *canvas = window.tracks()->canvas();
        QVERIFY(canvas);
        const auto clip = canvas->clipPresentation(originalId);
        QVERIFY(clip);
        const auto title = clip->titleViewportRect.intersected(canvas->boundingRect());
        QVERIFY(!title.isEmpty());
        const auto name = QStringLiteral("Renamed clip");
        replaceInlineText(canvas, canvas->mapToScene(title.center()).toPoint(), name);
        if (QTest::currentTestFailed())
            return;
        auto *bar = window.menuView();
        auto *menu = bar ? QuickMenu::fromAction(bar->actions().value(0)) : nullptr;
        QVERIFY(menu);
        openMainMenu(*bar, *menu);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(singingClip->name(), name);
        const auto renamed = canvas->clipPresentation(originalId);
        QVERIFY(renamed && !renamed->titleEditing);
        QTest::keyClick(bar->menuSurface(menu)->window(), Qt::Key_Escape);
        QTRY_VERIFY(!bar->menuSurface(menu));
        QVERIFY(runtime.history().undo(commandContext()));
    }
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto before = runtime.documentVersion();
    const auto invoke = [&](QKeySequence::StandardKey command, const char *menuText) {
        QTRY_VERIFY(trackWorkspace->tracksHaveFocus());
        if (useMenu)
            activateMainMenuAction(window, menuText);
        else
            QTest::keySequence(trackWorkspace, QKeySequence(command));
    };
    invoke(QKeySequence::SelectAll, "Select &all");
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{originalId});
    QGuiApplication::clipboard()->clear();
    invoke(QKeySequence::Copy, "&Copy");
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.playback().setPosition(commandContext(), 4800));
    invoke(QKeySequence::Paste, "&Paste");
    QCOMPARE(track->clips().count(), 2);
    Clip *pasted = nullptr;
    for (auto *candidate : track->clips()) {
        if (candidate->id() != originalId)
            pasted = candidate;
    }
    QVERIFY(pasted);
    QCOMPARE(pasted->start(), 4800);
    QCOMPARE(pasted->length(), originalLength);
    const auto afterPaste = runtime.documentVersion();
    QCOMPARE(afterPaste.revision, before.revision + 1);
    invoke(QKeySequence::SelectAll, "Select &all");
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    invoke(QKeySequence::Cut, "Cu&t");
    QCOMPARE(track->clips().count(), 0);
    QCOMPARE(runtime.documentVersion().revision, afterPaste.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(track->clips().count(), 2);
    invoke(QKeySequence::SelectAll, "Select &all");
    const auto beforeDelete = runtime.documentVersion();
    invoke(QKeySequence::Delete, "&Delete");
    QCOMPARE(track->clips().count(), 0);
    QCOMPARE(runtime.documentVersion().revision, beforeDelete.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(track->clips().count(), 2);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::editorCommandShortcutsRouteLyricsDialogs() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *clipEditor = window.editor()->clipEditorView();
    QVERIFY(clipEditor);
    clipEditor->onActiveClipChanged(singingClip->id());
    auto *piano = clipEditor->pianoRollView();
    auto *canvas = piano->canvas();
    QVERIFY(canvas && canvas->isVisible());
    QVERIFY(window.setPianoRollScale(1.0, 1.0));
    QVERIFY(window.centerPianoRollAt(1920, 60));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QTRY_VERIFY(editorViewController->supportsEditCommand(
        EditorInteraction::Command::FillLyrics));

    bool fillOpened = false;
    TestSupport::ModalDialogResponse<LyricDialog> fillResponse([&](LyricDialog &dialog) {
        fillOpened = true;
        QCOMPARE(dialog.transientParent(), &window);
        dialog.reject();
    });
    QTest::keyClick(&window, Qt::Key_L, Qt::ControlModifier);
    QTRY_VERIFY(fillOpened);
    QVERIFY(!TestSupport::visibleDialogForWindow<LyricDialog>(window));
    window.requestActivate();
    QTRY_VERIFY(window.isActive());

    QTest::keyClick(&window, Qt::Key_F, Qt::ControlModifier);
    QPointer<SearchDialog> search;
    QTRY_VERIFY((search = TestSupport::visibleDialogForWindow<SearchDialog>(window)));
    QCOMPARE(search->transientParent(), &window);
    search->reject();
    QTRY_VERIFY(!search);
}

void ApplicationGuiTests::parameterDeleteMenuFollowsTheFocusedPanelAndUndo_data() {
    QTest::addColumn<bool>("speakerMix");
    QTest::newRow("parameter-anchor") << false;
    QTest::newRow("speaker-mix-keyframe") << true;
}

void ApplicationGuiTests::parameterDeleteMenuFollowsTheFocusedPanelAndUndo() {
    QFETCH(bool, speakerMix);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto &runtime = *context->m_coreRuntime;
    Automation::CurveDraftDto draft;
    draft.type = Automation::CurveDraftDto::Type::Anchor;
    draft.nodes = {
        {.position = 240,  .value = 300},
        {.position = 960,  .value = 500},
        {.position = 1920, .value = 700}
    };
    QVERIFY(runtime.parameters().replaceParameter(commandContext(),
                                                  Automation::ClipId(singingClip->id()),
                                                  ParamInfo::MouthOpening, Param::Edited, {draft}));
    const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
    const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
    const SingerInfo singer({QStringLiteral("mix"), QStringLiteral("gui"), QVersionNumber(1, 0)},
                            QStringLiteral("Mix"), {bright, warm});
    SpeakerMixModel::SpeakerMixData mixDraft;
    mixDraft.mode = SpeakerMixModel::SingerSourceMode::DynamicMix;
    mixDraft.sources = {{bright}, {warm}};
    mixDraft.fixedWeights = {0.5};
    mixDraft.dynamicKeyframes = {
        {240,  {0.5} },
        {960,  {0.25}},
        {1920, {0.75}}
    };
    QVERIFY(runtime.parameters().applyClipSpeakerMix(
        commandContext(), Automation::ClipId(singingClip->id()), singer, bright, mixDraft));
    auto &editor = runtime.facade();
    QVERIFY(runtime.windowId());
    const auto version = runtime.documentVersion();
    const Automation::GuiCommandContext gui{.windowId = *runtime.windowId(),
                                            .source = Automation::InvocationSource::PublicMcp};
    const Automation::GuiDocumentCommandContext document{.documentId = version.documentId,
                                                         .expectedRevision = version.revision,
                                                         .windowId = gui.windowId,
                                                         .source = gui.source};
    QVERIFY(editor.setActiveClip(document, Automation::ClipId(singingClip->id())));
    QVERIFY(editor.showRegion(gui, EditorViewGlobal::Region::Parameters));
    QVERIFY(editor.setParameterForeground(document, ParamInfo::MouthOpening));
    QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Draw));
    QVERIFY(editor.setParameterValueViewport(document, {.centerRatio = 0.5, .verticalScale = 1}));
    QVERIFY(editor.setClipEditorTimeViewport(gui, {.centerTick = 1440, .horizontalScale = 1}));
    auto *panel = window.editor()->clipEditorView()->paramEditorView();
    QVERIFY(panel);
    auto *parameterCanvas = panel->canvasItem();
    QVERIFY(parameterCanvas && parameterCanvas->isVisible());
    auto *surface = parameterCanvas->window();
    QVERIFY(surface && surface->isVisible());
    auto *foreground = parameterCanvas->foregroundLayer();
    QVERIFY(foreground);
    if (speakerMix)
        QVERIFY(editor.setParameterForeground(document, ParamInfo::SpeakerMix));
    else
        QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Anchor));
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::Parameters));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::Parameters);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto before = runtime.documentVersion();
    const auto originalMix = singingClip->speakerMixData();
    const auto curve = [&] {
        return dynamic_cast<const AnchorCurve *>(
            singingClip->params.getParamByName(ParamInfo::MouthOpening)
                ->curves(Param::Edited)
                .value(0));
    };
    QVERIFY(curve());
    const auto originalCurveId = curve()->id();
    const auto originalNodes = curve()->nodes().toList();
    QCOMPARE(originalNodes.size(), 3);
    QList<int> originalNodeIds;
    for (const auto *node : originalNodes)
        originalNodeIds.append(node->id());
    const auto firstNodeId = originalNodes.first()->id();
    const auto lastNodeId = originalNodes.last()->id();
    auto *mix = parameterCanvas->speakerMixView();
    QVERIFY(mix);
    const auto visible = parameterCanvas->visibleRect();
    const auto ratio =
        (960 - parameterCanvas->startTick()) / (parameterCanvas->endTick() - parameterCanvas->startTick());
    const auto y =
        speakerMix ? mix->mapToItem(parameterCanvas, QPointF(0, mix->height() * 0.9)).y()
                   : foreground->sceneYForValue(500) - visible.top();
    const QPointF position(ratio * visible.width(), y);
    QVERIFY(parameterCanvas->contains(position));
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier,
                      parameterCanvas->mapToScene(position).toPoint());
    if (speakerMix)
        QCOMPARE(mix->selectedKeyframeIndex(), 1);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
    auto *bar = window.menuView();
    QVERIFY(bar);
    QAction *remove = nullptr;
    for (auto *entry : bar->actions()) {
        if (auto *menu = QuickMenu::fromAction(entry)) {
            for (auto *action : menu->actions()) {
                if (action->shortcut() == QKeySequence(QKeySequence::Delete))
                    remove = action;
            }
        }
    }
    QVERIFY(remove && remove->isEnabled());
    QSignalSpy removed(remove, &QAction::triggered);
    QTRY_VERIFY(panel->hasEditorFocus());
    activateMainMenuAction(window, "&Delete");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(removed.size(), 1);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    auto expectedMix = originalMix;
    if (speakerMix)
        expectedMix.dynamicKeyframes.removeAt(1);
    QCOMPARE(singingClip->speakerMixData(), expectedMix);
    QCOMPARE(mix->committedMixData(), expectedMix);
    QCOMPARE(mix->workingMixData(), expectedMix);
    QVERIFY(curve());
    QCOMPARE(curve()->id(), originalCurveId);
    const auto remaining = curve()->nodes().toList();
    QCOMPARE(remaining.size(), speakerMix ? 3 : 2);
    QCOMPARE(remaining.first()->id(), firstNodeId);
    QCOMPARE(remaining.last()->id(), lastNodeId);
    QCOMPARE(remaining.first()->pos(), 240);
    QCOMPARE(remaining.first()->value(), 300);
    QCOMPARE(remaining.last()->pos(), 1920);
    QCOMPARE(remaining.last()->value(), 700);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QCOMPARE(singingClip->speakerMixData(), originalMix);
    QCOMPARE(mix->committedMixData(), originalMix);
    QCOMPARE(mix->workingMixData(), originalMix);
    QVERIFY(curve());
    QCOMPARE(curve()->id(), originalCurveId);
    QList<int> restoredNodeIds;
    for (const auto *node : curve()->nodes())
        restoredNodeIds.append(node->id());
    QCOMPARE(restoredNodeIds, originalNodeIds);
    QVERIFY(!historyManager->canUndo());
}
