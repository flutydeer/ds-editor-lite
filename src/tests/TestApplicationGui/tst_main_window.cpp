#include "tst_application_gui.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/PanelControls.h"
#include "../TestSupport/MainWindowFixture.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/TrackController.h"
#include "Controller/AppController.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "Controller/EditorViewController.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorCanvas.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/SpeakerMixEditorView.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MixConsole/MixConsoleView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/MainWindow.h"

#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/History/HistoryManager.h>
#include <lite/History/ActionSequence.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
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
#include <QClipboard>
#include <QCursor>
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
using TestSupport::clickPanelButton;

void ApplicationGuiTests::openingZeroLengthSingingClipPreservesTheNextProjectViewport() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto preserveFailureFiles = qScopeGuard([&] {
        if (QTest::currentTestFailed())
            files.setAutoRemove(false);
    });
    AppModel source;
    auto *track = new Track;
    auto *clip = new SingingClip;
    clip->setLength(0);
    clip->setClipLen(0);
    track->insertClip(clip);
    QVERIFY(source.appendTrack(track));
    DspxProjectConverter converter;
    QString error;
    const auto emptyPath = files.filePath(QStringLiteral("empty-singing-clip.dspx"));
    QVERIFY2(converter.save(emptyPath, &source, error), qPrintable(error));
    clip->setLength(3840);
    clip->setClipLen(3840);
    auto *note = new Note;
    note->setLocalStart(480);
    note->setLength(480);
    note->setKeyIndex(60);
    note->setLyric(QStringLiteral("la"));
    clip->insertNote(note);
    const auto normalPath = files.filePath(QStringLiteral("normal-singing-clip.dspx"));
    QVERIFY2(converter.save(normalPath, &source, error), qPrintable(error));

    MainWindowFixture main;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(true)));
    main.show();
    if (QTest::currentTestFailed())
        return;
    auto *arrangement = main.window->tracks()->canvas();
    QVERIFY(arrangement && arrangement->startTick() < 0 && arrangement->endTick() > 0);
    auto *piano = main.window->editor()->clipEditorView()->pianoRollView()->canvas();
    QVERIFY(piano);
    const auto dockedHeight = piano->height();
    QVERIFY(main.window->setEditorPanelVisibility(false, true));
    QTRY_VERIFY(piano->height() > dockedHeight);
    QVERIFY(qAbs(piano->centerKeyIndex() - 63.5) < 0.05);
    QVERIFY(piano->centerAt(480, 40));
    const auto topKey = piano->topKeyIndex();
    QVERIFY(main.window->setEditorPanelVisibility(true, true));
    QTRY_COMPARE(piano->height(), dockedHeight);
    QCOMPARE(piano->topKeyIndex(), topKey);
    const auto original = runtime.documentVersion().documentId;
    documentWorkflowController->requestOpen(emptyPath);
    QTRY_VERIFY_WITH_TIMEOUT(!documentWorkflowController->busy() &&
                                 runtime.documentVersion().documentId != original,
                             10000);
    QVERIFY(clipController->clip());
    QCOMPARE(clipController->clip()->length(), 0);
    QVERIFY(std::isfinite(piano->scaleX()) && piano->scaleX() > 0.0);
    QVERIFY(std::isfinite(piano->endTick()) && piano->endTick() > piano->startTick());
    const auto emptyDocument = runtime.documentVersion().documentId;
    documentWorkflowController->requestOpen(normalPath);
    QTRY_VERIFY_WITH_TIMEOUT(!documentWorkflowController->busy() &&
                                 runtime.documentVersion().documentId != emptyDocument,
                             10000);
    QCOMPARE(main.window->editor()->clipEditorView()->pianoRollView()->canvas(), piano);
    auto *loaded = dynamic_cast<SingingClip *>(clipController->clip());
    QVERIFY(loaded);
    QCOMPARE(loaded->notes().count(), 1);
    auto *surface = piano->window();
    QVERIFY(surface && piano->isVisible());
    QVERIFY(std::isfinite(piano->scaleX()) && piano->scaleX() > 0.0);
    QVERIFY(std::isfinite(piano->startTick()) && std::isfinite(piano->endTick()));
    QVERIFY(piano->endTick() > piano->startTick());
    const auto *loadedNote = *loaded->notes().begin();
    const auto noteId = loadedNote->id();
    const auto position = TestSupport::pianoPoint(
        *piano, loaded->start() + loadedNote->localStart() + loadedNote->length() * 0.5,
        loadedNote->keyIndex());
    QVERIFY(piano->contains(position));
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier,
                      piano->mapToScene(position).toPoint());
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{noteId});
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::activeNoteGestureProtectsItsClipFromPublicEdits() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto id = Automation::ClipId(singingClip->id());
    const auto base = runtime.documentVersion();
    const Automation::CommandContext request{.expected = base,
                                             .source = Automation::InvocationSource::PublicMcp};
    auto admitted = request;
    QVERIFY(runtime.dispatcher().admitDocumentTask(admitted));
    const auto name = singingClip->name();
    {
        const auto gesture = editSessionManager->beginTransaction(AppStatus::EditObjectType::Note,
                                                                  id.value(), {}, {}, {}, {}, true);
        const auto finish = qScopeGuard(
            [&] { editSessionManager->endTransaction(gesture, EditSessionEndReason::Cancel); });
        const auto edit = runtime.project().renameClip(request, id, "Phrase during edit");
        QVERIFY(!edit);
        QCOMPARE(edit.getError().code, Automation::AutomationErrorCode::Busy);
        QCOMPARE(edit.getError().reason, QStringLiteral("edit_gesture"));
        const auto completion = runtime.project().renameClip(admitted, id, "Task during edit");
        QVERIFY(!completion);
        QCOMPARE(completion.getError().reason, QStringLiteral("edit_gesture"));
        QCOMPARE(runtime.documentVersion(), base);
        QCOMPARE(singingClip->name(), name);
        QVERIFY(runtime.timeline().setMasterPan(request, 0.3));
    }
    QVERIFY(runtime.project().renameClip(request, id, "Phrase after edit"));
    QCOMPARE(singingClip->name(), QStringLiteral("Phrase after edit"));
}

void ApplicationGuiTests::guiPropertyEditsInvalidateOnlyChangedFields() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    auto &model = *context->m_appModel;
    auto *track = model.tracks().first();
    const Automation::TrackId trackId(track->id());
    const Automation::ClipId clipId(singingClip->id());
    const Automation::CommandContext request{.expected = runtime.documentVersion(),
                                             .source = Automation::InvocationSource::PublicMcp};

    Track::TrackProperties properties(*track);
    properties.pan = 0.25;
    TrackController::changeTrackProperty(properties);
    Clip::ClipCommonProperties clip(*singingClip);
    clip.name = "Take 2";
    TrackController::onClipPropertyChanged(clip);
    TrackController::setClipsMute({clipId.value()}, true);
    auto master = model.masterControl();
    master.setPan(-0.5);
    AppController::editMasterControl(master);

    QVERIFY(runtime.project().renameTrack(request, trackId, "Voice"));
    QVERIFY(runtime.project().setClipGain(request, clipId, 0.8));
    QVERIFY(runtime.timeline().setMasterGain(request, 0.75));
    const auto beforeConflict = runtime.documentVersion();
    const auto expectConflict = [](const auto &edit) {
        QVERIFY(!edit);
        QCOMPARE(edit.getError().code, Automation::AutomationErrorCode::RevisionConflict);
        QCOMPARE(edit.getError().reason, QStringLiteral("target_changed"));
    };
    expectConflict(runtime.project().setTrackPan(request, trackId, 0));
    expectConflict(runtime.project().renameClip(request, clipId, "Take 1"));
    expectConflict(runtime.project().setClipMute(request, clipId, false));
    expectConflict(runtime.timeline().setMasterPan(request, 0));
    QCOMPARE(runtime.documentVersion(), beforeConflict);
    QCOMPARE(track->name(), QStringLiteral("Voice"));
    QCOMPARE(track->control().pan(), 0.25);
    QCOMPARE(singingClip->name(), QStringLiteral("Take 2"));
    QVERIFY(singingClip->mute());
    QCOMPARE(singingClip->gain(), 0.8);
    QCOMPARE(model.masterControl().pan(), -0.5);
    QCOMPARE(model.masterControl().gain(), 0.75);
}

void ApplicationGuiTests::editorAutomationConfiguresTheVisibleWorkspaceWithoutEditingTheDocument() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto &runtime = *context->m_coreRuntime;
    auto &editor = runtime.facade();
    QVERIFY(runtime.windowId());
    QVERIFY(runtime.project().patchClipProperties(
        commandContext(),
        {.id = Automation::ClipId(singingClip->id()), .length = 38400, .clipLen = 38400}));
    const auto before = runtime.documentVersion();
    const Automation::GuiCommandContext gui{.windowId = *runtime.windowId(),
                                            .source = Automation::InvocationSource::PublicMcp};
    const Automation::GuiDocumentCommandContext document{.documentId = before.documentId,
                                                         .baseRevision = before.revision,
                                                         .windowId = gui.windowId,
                                                         .source = gui.source};
    const auto quantize = appStatus->pianoRollQuantize.get();
    const auto quantizeEnabled = appStatus->pianoRollQuantizeEnabled.get();
    const auto trackFollowing = appStatus->trackAutoPageTurnEnabled.get();
    const auto pianoFollowing = appStatus->pianoRollAutoPageTurnEnabled.get();
    const auto restore = qScopeGuard([&] {
        appStatus->pianoRollQuantize = quantize;
        appStatus->pianoRollQuantizeEnabled = quantizeEnabled;
        appStatus->trackAutoPageTurnEnabled = trackFollowing;
        appStatus->pianoRollAutoPageTurnEnabled = pianoFollowing;
    });
    QVERIFY(editor.setActiveClip(document, Automation::ClipId(singingClip->id())));
    const auto model = TestSupport::projectSnapshot(*appModel);
    historyManager->reset();
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::TrackPanel));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::TrackPanel);
    const auto originalView = window.captureEditorViewState();
    QVERIFY(editor.setPanelVisibility(gui, true, false));
    QVERIFY(!window.captureEditorViewState().layout.bottomPanelVisible);
    QVERIFY(editor.showRegion(gui, EditorViewGlobal::Region::Parameters));
    QVERIFY(editor.setParameterForeground(document, ParamInfo::Gender));
    QVERIFY(editor.setParameterBackground(document, ParamInfo::Breathiness));
    QVERIFY(editor.swapParameters(document));
    QCOMPARE(window.captureEditorViewState().parameters.foreground, ParamInfo::Breathiness);
    QCOMPARE(window.captureEditorViewState().parameters.background, ParamInfo::Gender);
    QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Shape));
    QVERIFY(editor.setParameterValueViewport(document, {.centerRatio = 0.6, .verticalScale = 2}));
    QCOMPARE(window.captureEditorViewState().parameters.editMode,
             EditorViewGlobal::ParameterEditMode::Shape);
    QCOMPARE(window.captureEditorViewState().parameters.verticalScale, 2.0);
    QVERIFY(std::abs(window.captureEditorViewState().parameters.centerRatio - 0.6) < 0.01);
    QVERIFY(editor.showRegion(gui, EditorViewGlobal::Region::PianoRoll));
    QVERIFY(editor.setClipEditorTimeViewport(gui, {.centerTick = 1440, .horizontalScale = 2}));
    QVERIFY(editor.setPianoRollPitchViewport(gui, {.centerKeyIndex = 64, .verticalScale = 1.5}));
    QCOMPARE(window.captureEditorViewState().pianoRoll.horizontalScale, 2.0);
    QCOMPARE(window.captureEditorViewState().pianoRoll.verticalScale, 1.5);
    QVERIFY(std::abs(window.captureEditorViewState().pianoRoll.centerTick - 1440) < 8);
    QVERIFY(std::abs(window.captureEditorViewState().pianoRoll.centerKeyIndex - 64) < 0.1);
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::Parameters));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::Parameters);
    const auto focusedParameters = window.captureEditorViewState();
    QVERIFY(editor.setPanelVisibility(gui, true, false));
    QVERIFY(!window.captureEditorViewState().layout.bottomPanelVisible);
    QVERIFY(editor.restoreView(gui, focusedParameters));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::Parameters);
    QVERIFY(window.captureEditorViewState().layout.bottomPanelVisible);
    QCOMPARE(window.captureEditorViewState().parameters, focusedParameters.parameters);
    QVERIFY(editor.setPanelVisibility(gui, true, false));
    QVERIFY(!window.captureEditorViewState().layout.bottomPanelVisible);
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::PianoRoll));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::PianoRoll);
    const auto pianoLayout = window.captureEditorViewState().layout;
    QVERIFY(pianoLayout.bottomPanelVisible && pianoLayout.pianoRollVisible);
    QCOMPARE(pianoLayout.bottomPanelPageId, QStringLiteral("ClipEditor"));
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editor.setPianoRollQuantize(gui, 8, true));
    QCOMPARE(appStatus->pianoRollQuantize.get(), 8);
    QVERIFY(appStatus->pianoRollQuantizeEnabled);
    QVERIFY(editor.setAutoPageTurn(gui, Automation::EditorAutoPageTarget::TrackPanel, false));
    QVERIFY(editor.setAutoPageTurn(gui, Automation::EditorAutoPageTarget::PianoRoll, false));
    QVERIFY(!appStatus->trackAutoPageTurnEnabled && !appStatus->pianoRollAutoPageTurnEnabled);
    QVERIFY(editor.setPanelVisibility(gui, false, true));
    QVERIFY(!window.captureEditorViewState().layout.trackPanelVisible);
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::TrackPanel));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::TrackPanel);
    QVERIFY(window.captureEditorViewState().layout.trackPanelVisible);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editor.setTrackPanelViewport(gui, {.centerTick = 1920, .horizontalScale = 1.5}));
    QCOMPARE(window.captureEditorViewState().trackPanel.horizontalScale, 1.5);
    const auto state = editor.getEditorState(before.documentId, gui.windowId);
    QVERIFY(state && state.get().view);
    QCOMPARE(state.get().view->parameters, window.captureEditorViewState().parameters);
    QCOMPARE(state.get().selection.activeClipId,
             std::optional(Automation::ClipId(singingClip->id())));
    auto *clipPage = window.editor()->clipEditorView();
    auto *canvas = clipPage->pianoRollView()->canvas();
    QVERIFY(canvas && canvas->isVisible());
    auto *parameterPanel = clipPage->paramEditorView();
    QVERIFY(parameterPanel);
    auto *parameterCanvas = parameterPanel->canvasItem();
    QVERIFY(parameterCanvas && parameterCanvas->isVisible());
    auto *parameterInput = parameterCanvas->window();
    QVERIFY(parameterInput && parameterInput->isVisible());
    const auto valueViewport = window.captureEditorViewState().parameters;
    ulong wheelTimestamp = 1;
    for (const auto modifier : {Qt::ControlModifier, Qt::ShiftModifier}) {
        const auto scale = canvas->scaleX();
        const auto startTick = canvas->startTick();
        const auto position = parameterCanvas->boundingRect().center();
        QWheelEvent wheel(parameterCanvas->mapToScene(position),
                          parameterCanvas->mapToGlobal(position),
                          QPoint(0, modifier == Qt::ControlModifier ? 40 : -80), {},
                          Qt::NoButton, modifier, Qt::ScrollUpdate, false);
        wheel.setTimestamp(wheelTimestamp++);
        QGuiApplication::sendEvent(parameterInput, &wheel);
        if (modifier == Qt::ControlModifier) {
            QTRY_VERIFY(canvas->scaleX() > scale);
        } else {
            QTRY_VERIFY(canvas->startTick() > startTick);
            QCOMPARE(canvas->scaleX(), scale);
        }
        QTRY_COMPARE(parameterCanvas->scaleX(), canvas->scaleX());
        QTRY_COMPARE(parameterCanvas->startTick(), canvas->startTick());
        const auto currentValues = window.captureEditorViewState().parameters;
        QCOMPARE(currentValues.centerRatio, valueViewport.centerRatio);
        QCOMPARE(currentValues.verticalScale, valueViewport.verticalScale);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
        QVERIFY(!historyManager->canUndo());
    }
    canvas->setHorizontalBarValue(0);
    const auto atEdge = canvas->startTick();
    const auto saved = canvas->viewState();
    auto *pad = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad);
    const auto pan = [&](Qt::ScrollPhase phase, int pixels) {
        const auto local = parameterCanvas->boundingRect().center();
        QWheelEvent event(parameterCanvas->mapToScene(local), parameterCanvas->mapToGlobal(local),
                          {pixels, 0}, {pixels * 2, 0}, Qt::NoButton, Qt::NoModifier, phase, false,
                          Qt::MouseEventSynthesizedBySystem, pad);
        QGuiApplication::sendEvent(parameterInput, &event);
        QVERIFY(event.isAccepted());
    };
    pan(Qt::ScrollBegin, 65);
    QVERIFY(canvas->startTick() < atEdge);
    QCOMPARE(parameterCanvas->startTick(), canvas->startTick());
    QCOMPARE(canvas->viewState(), saved);
    pan(Qt::ScrollEnd, 0);
    QTRY_COMPARE(canvas->startTick(), atEdge);
    QCOMPARE(parameterCanvas->startTick(), atEdge);
    QVERIFY(editor.setClipEditorTimeViewport(gui, {.centerTick = 1440, .horizontalScale = 2}));
    QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Draw));
    auto *foreground = parameterCanvas->foregroundLayer();
    QVERIFY(foreground);
    const auto initial = parameterCanvas->boundingRect().center() - QPointF(40, 0);
    const auto final = initial + QPointF(80, -20);
    QVERIFY(parameterCanvas->contains(initial) && parameterCanvas->contains(final));
    const auto press = parameterCanvas->mapToScene(initial).toPoint();
    const auto release = parameterCanvas->mapToScene(final).toPoint();
    QSignalSpy started(foreground, &ParamCurveModel::editStarted);
    QSignalSpy committed(foreground, &ParamCurveModel::editCommitted);
    bool pressed = true;
    const auto releaseInput = qScopeGuard([&] {
        if (pressed) {
            QTest::keyClick(parameterInput, Qt::Key_Escape);
            QTest::mouseRelease(parameterInput, Qt::LeftButton, Qt::NoModifier, release);
        }
    });
    QTest::mousePress(parameterInput, Qt::LeftButton, Qt::NoModifier, press);
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(parameterInput->mapToGlobal(release)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QGuiApplication::sendEvent(parameterInput, &move);
    QTRY_COMPARE(started.count(), 1);
    QTRY_COMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::Param);
    QTRY_VERIFY(!foreground->editedCurves().isEmpty());
    const auto drawingState = window.captureEditorViewState().parameters;
    const auto rejected =
        editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Shape);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::Busy);
    QCOMPARE(window.captureEditorViewState().parameters, drawingState);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
    QTest::keyClick(parameterInput, Qt::Key_Escape);
    QTest::mouseRelease(parameterInput, Qt::LeftButton, Qt::NoModifier, release);
    pressed = false;
    QTRY_COMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
    QTRY_VERIFY(foreground->editedCurves().isEmpty());
    QCOMPARE(committed.count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Shape));
    QCOMPARE(window.captureEditorViewState().parameters.editMode,
             EditorViewGlobal::ParameterEditMode::Shape);
    const auto previousPlayback = runtime.playback().getPlayback(before.documentId);
    QVERIFY(previousPlayback);
    const auto restorePlayback = qScopeGuard([&] {
        QVERIFY(runtime.playback().setPosition(commandContext(), previousPlayback.get().position));
        QVERIFY(runtime.playback().setLastPosition(commandContext(),
                                                   previousPlayback.get().lastPosition));
    });
    const auto initialStart = canvas->startTick();
    const auto initialEnd = canvas->endTick();
    const auto span = initialEnd - initialStart;
    QVERIFY(std::isfinite(span) && span > 0);
    QVERIFY(runtime.playback().seek(commandContext(), initialEnd + span * 2));
    QCOMPARE(canvas->startTick(), initialStart);
    QVERIFY(editor.setAutoPageTurn(gui, Automation::EditorAutoPageTarget::PianoRoll, true));
    const auto distantTick = initialEnd + span * 3;
    QVERIFY(runtime.playback().seek(commandContext(), distantTick));
    QTRY_VERIFY(std::abs(canvas->startTick() - distantTick) < 8);
    const auto pageStart = canvas->startTick();
    const auto pageEnd = canvas->endTick();
    const auto nextPageTick = pageEnd + span * 0.25;
    QVERIFY(runtime.playback().seek(commandContext(), nextPageTick));
    const auto pageRatio =
        static_cast<double>(appOptions->appearance()->autoPageTurnRatioPercent) / 100.0;
    const auto triggerTick = pageStart + (pageEnd - pageStart) * pageRatio;
    QTRY_VERIFY(std::abs(canvas->startTick() - triggerTick) < 8);
    QVERIFY(canvas->startTick() <= nextPageTick && canvas->endTick() >= nextPageTick);
    const auto backwardTick = std::max(0.0, initialStart + span * 0.5);
    QVERIFY(runtime.playback().seek(commandContext(), backwardTick));
    QTRY_VERIFY(std::abs(canvas->startTick() - backwardTick) < 8);
    QVERIFY(editor.restoreView(gui, originalView));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::TrackPanel);
    QCOMPARE(window.captureEditorViewState().layout, originalView.layout);
    QCOMPARE(window.captureEditorViewState().parameters.foreground,
             originalView.parameters.foreground);
    QCOMPARE(window.captureEditorViewState().parameters.background,
             originalView.parameters.background);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::panelButtonsAndClipDoubleClickRestoreTheEditorView() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *bottom = window.editor();
    auto *tracks = window.tracks()->canvas();
    QVERIFY(bottom);
    QVERIFY(tracks);
    auto *workspace = &window;
    QVERIFY(workspace);
    bottom->clipEditorView()->onActiveClipChanged(singingClip->id());
    QTRY_VERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QVERIFY(window.setTrackPanelScale(1.5, 1.0));
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    QVERIFY(window.setPianoRollScale(1.5, 1.25));
    QVERIFY(window.centerPianoRollAt(1920, 62));
    QVERIFY(window.setParameterForeground(ParamInfo::MouthOpening));
    QVERIFY(window.setParameterBackground(ParamInfo::Breathiness));
    QVERIFY(window.setParameterEditMode(EditorViewGlobal::ParameterEditMode::Shape));
    QVERIFY(window.setParameterValueViewport(0.4, 2));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QCoreApplication::processEvents();
    const auto saved = window.captureEditorViewState();
    const auto sizes = workspace->panelSizes();
    QVERIFY(sizes.at(0) > 0 && sizes.at(1) > 0);
    auto &runtime = *context->m_coreRuntime;
    historyManager->reset();
    const auto before = runtime.documentVersion();
    clickPanelButton(*bottom, "btnPanelMaximize");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(workspace->panelSizes().at(0), 0);
    QVERIFY(appStatus->trackPanelCollapsed);
    QVERIFY(!appStatus->bottomPanelCollapsed);
    clickPanelButton(*bottom, "btnPanelMaximize");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(workspace->panelSizes(), sizes);
    clickPanelButton(*bottom, "btnPanelHide");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(workspace->panelSizes().at(1), 0);
    QVERIFY(appStatus->bottomPanelCollapsed);
    auto *trackItem = tracks;
    auto *trackInput = tracks->window();
    QVERIFY(trackInput && trackItem);
    QCOMPARE(trackInput, workspace);
    const auto clipItem = trackItem->clipPresentation(singingClip->id());
    QVERIFY(clipItem);
    const auto visible = clipItem->viewportRect.intersected(trackItem->boundingRect());
    QVERIFY(!visible.isEmpty());
    const auto point = trackItem->mapToScene(visible.center()).toPoint();
    QTest::mouseDClick(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTest::mouseRelease(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_VERIFY(!appStatus->bottomPanelCollapsed);
    QCOMPARE(bottom->currentPageId(), QStringLiteral("ClipEditor"));
    QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QVERIFY(window.setPianoRollScale(0.75, 1.0));
    QVERIFY(window.setParameterEditMode(EditorViewGlobal::ParameterEditMode::Draw));
    QVERIFY(window.restoreEditorViewState(saved));
    QCoreApplication::processEvents();
    const auto restored = window.captureEditorViewState();
    QCOMPARE(restored.layout, saved.layout);
    QCOMPARE(restored.parameters, saved.parameters);
    QCOMPARE(restored.pianoRoll.horizontalScale, saved.pianoRoll.horizontalScale);
    QCOMPARE(restored.pianoRoll.verticalScale, saved.pianoRoll.verticalScale);
    auto *piano = bottom->clipEditorView()->pianoRollView()->canvas();
    QVERIFY(piano);
    const auto tickPerPixel = (piano->endTick() - piano->startTick()) / piano->width();
    QVERIFY(qAbs(restored.pianoRoll.centerTick - saved.pianoRoll.centerTick) <= tickPerPixel);
    auto invalid = saved;
    invalid.layout.bottomPanelPageId = QStringLiteral("missing-page");
    QVERIFY(!window.restoreEditorViewState(invalid));
    QCOMPARE(window.captureEditorViewState(), restored);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::clipDoubleClickRestoresAndActivatesTheDetachedEditor() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *bottom = window.editor();
    auto *tracks = window.tracks()->canvas();
    QVERIFY(bottom && tracks);
    bottom->clipEditorView()->onActiveClipChanged(singingClip->id());
    QTRY_VERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QVERIFY(window.setTrackPanelScale(1.5, 1.0));
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QCoreApplication::processEvents();

    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());

    auto *trackItem = tracks;
    auto *trackInput = tracks->window();
    QVERIFY(trackInput && trackItem);
    const auto clipItem = trackItem->clipPresentation(singingClip->id());
    QVERIFY(clipItem);
    const auto visible = clipItem->viewportRect.intersected(trackItem->boundingRect());
    QVERIFY(!visible.isEmpty());
    const auto point = trackItem->mapToScene(visible.center()).toPoint();

    // A minimized editor window must come back and take focus from the
    // arrangement that received the double click.
    detached->showMinimized();
    QTRY_VERIFY(detached->windowStates().testFlag(Qt::WindowMinimized));
    window.raise();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QTest::mouseDClick(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTest::mouseRelease(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_VERIFY(!detached->windowStates().testFlag(Qt::WindowMinimized));
    QTRY_VERIFY(detached->isVisible());
    QTRY_COMPARE(QGuiApplication::focusWindow(), detached);

    // A visible editor window behind the arrangement must be activated too.
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QTest::mouseDClick(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTest::mouseRelease(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_COMPARE(QGuiApplication::focusWindow(), detached);
}
