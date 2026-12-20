#include "tst_application_gui.h"
#include "ParameterEditorFixture.h"
#include "QuickParameterInputs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/Utils/ParamUtils.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/VoicebankFixture.h"

#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <QApplication>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QContextMenuEvent>
#include <QtTest/QTest>

#include <algorithm>

using ParameterInputs::defaultSingingClip;
using ParameterInputs::ParameterEditorFixture;

void ApplicationGuiTests::nativeClipEditorKeepsParameterEditsAcrossWindows() {
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    appStatus->activeClipId = -1;
    QQuickWindow docked;
    QQuickItem dockedSlot(docked.contentItem());
    docked.resize(880, 580);
    dockedSlot.setPosition({17, 19});
    dockedSlot.setSize({840, 540});

    QQuickWindow detached;
    QQuickItem detachedSlot(detached.contentItem());
    detached.resize(900, 600);
    detachedSlot.setPosition({29, 27});
    detachedSlot.setSize({840, 540});

    auto lifetime = std::make_unique<ClipEditorView>();
    auto &editor = *lifetime;
    editor.attachQuickContent(&dockedSlot);
    TestSupport::showQuickEditorWindow(docked, docked.size());
    if (QTest::currentTestFailed())
        return;
    const auto *empty = ParameterInputs::find(&dockedSlot, QStringLiteral("clipEditorPlaceholder"));
    QVERIFY(empty && empty->isVisible() && !empty->property("text").toString().isEmpty());

    appStatus->activeClipId = clip->id();
    QVERIFY(editor.hasActiveSingingClip());
    QVERIFY(!empty->isVisible());
    QVERIFY(editor.setRegionVisibility(true, true));
    auto *parameterPanel = editor.paramEditorView();
    auto *foreground = ParameterInputs::find(&dockedSlot, "cbForegroundParam");
    QVERIFY(parameterPanel && foreground);
    ParameterInputs::choose(*parameterPanel, *foreground,
                            paramUtils->nameFromType(ParamInfo::MouthOpening),
                            ParameterInputs::ChoiceInput::Pointer);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(editor.parameterViewState().foreground, ParamInfo::MouthOpening);
    auto *canvas = parameterPanel->canvasItem();
    QVERIFY(canvas);
    QVERIFY(canvas->window() == &docked && canvas->height() > 80);

    auto *grip = ParameterInputs::find(&dockedSlot, QStringLiteral("pianoParameterDivider"));
    QVERIFY(grip);
    const auto point = [](const QQuickItem &item) {
        return item.mapToScene(item.boundingRect().center()).toPoint();
    };
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const auto panelHeight = canvas->height();
    const auto divider = point(*grip);

    const auto raisedDivider = divider - QPoint(0, 42);
    QTest::mousePress(&docked, Qt::LeftButton, Qt::NoModifier, divider);
    QTest::mouseMove(&docked, raisedDivider);
    QVERIFY(canvas->height() > panelHeight);
    QTest::mouseRelease(&docked, Qt::LeftButton, Qt::NoModifier, raisedDivider);
    const auto resizedHeight = canvas->height();

    QVERIFY(editor.setParameterEditMode(EditorViewGlobal::ParameterEditMode::Draw));
    QVERIFY(editor.setTimeViewport(1440, 2.0));

    const auto curvePoint = [&](double tick, double value) {
        const double x = (clip->start() + tick - canvas->startTick()) * canvas->width() /
                         (canvas->endTick() - canvas->startTick());
        return canvas->mapToScene({x, canvas->foregroundLayer()->sceneYForValue(value)}).toPoint();
    };
    const auto first = curvePoint(960, 300);
    const auto last = curvePoint(1440, 720);
    QVERIFY(canvas->contains(canvas->mapFromScene(first)) &&
            canvas->contains(canvas->mapFromScene(last)));
    QTest::mousePress(&docked, Qt::LeftButton, Qt::NoModifier, first);
    QTest::mouseMove(&docked, last);
    QVERIFY(editSessionManager->hasActiveTransaction());

    editor.attachQuickContent(&detachedSlot);
    QTest::mouseRelease(&docked, Qt::LeftButton, Qt::NoModifier, last);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    TestSupport::showQuickEditorWindow(detached, detached.size());
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(canvas->window(), &detached);
    QCOMPARE(canvas->height(), resizedHeight);
    QCOMPARE(editor.parameterViewState().foreground, ParamInfo::MouthOpening);
    QVERIFY(editor.focusRegion(EditorViewGlobal::Region::Parameters));
    QCOMPARE(editor.focusedRegion(), EditorViewGlobal::Region::Parameters);

    const auto start = curvePoint(960, 300), end = curvePoint(1440, 720);
    QTest::mousePress(&detached, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(&detached, end);
    QTest::mouseRelease(&detached, Qt::LeftButton, Qt::NoModifier, end);
    auto *parameter = clip->params.getParamByName(ParamInfo::MouthOpening);
    QVERIFY(parameter);
    QCOMPARE(parameter->curves(Param::Edited).size(), 1);
    QVERIFY(context->m_coreRuntime->history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);

    editor.attachQuickContent(&dockedSlot);
    QCOMPARE(canvas->window(), &docked);
    QVERIFY(canvas->isVisible());
    docked.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &docked);
    const auto restart = curvePoint(960, 300), finish = curvePoint(1440, 720);
    QVERIFY(canvas->contains(canvas->mapFromScene(restart)));
    QVERIFY(canvas->contains(canvas->mapFromScene(finish)));
    QTest::mousePress(&docked, Qt::LeftButton, Qt::NoModifier, restart);
    QTest::mouseMove(&docked, finish);
    QVERIFY(editSessionManager->hasActiveTransaction());
    lifetime.reset();
    QTest::mouseRelease(&docked, Qt::LeftButton, Qt::NoModifier, finish);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
}

void ApplicationGuiTests::parameterToolbarSwapsTheVisiblePairWithoutEditingTheDocument_data() {
    QTest::addColumn<bool>("withVoice");
    QTest::newRow("unselected-voice") << false;
    QTest::newRow("unsupported-parameter-acknowledgment") << true;
}

void ApplicationGuiTests::parameterToolbarSwapsTheVisiblePairWithoutEditingTheDocument() {
    QFETCH(bool, withVoice);
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    auto &runtime = *context->m_coreRuntime;
    if (withVoice) {
        SingerInfo singer;
        for (const auto &package : packageManager->installedPackages().successfulPackages) {
            for (const auto &candidate : package.singers()) {
                if (candidate.singerId() == TestSupport::fixtureSingerId())
                    singer = candidate;
            }
        }
        QVERIFY(!singer.isEmpty() && !singer.speakers().isEmpty());
        if (paramUtils->isSupportedBySinger(ParamInfo::MouthOpening, singer))
            QSKIP("The configured singer supports Mouth Opening, so no unsupported prompt applies");
        QVERIFY(runtime.parameters().selectClipSingleSpeaker(
            commandContext(), Automation::ClipId(clip->id()), singer, singer.speakers().first()));
    }
    Automation::CurveDraftDto curve;
    curve.localStart = 240;
    curve.step = 5;
    for (const auto name : {ParamInfo::MouthOpening, ParamInfo::Gender}) {
        curve.values = QList<int>(192, name == ParamInfo::MouthOpening ? 200 : -500);
        QVERIFY(runtime.parameters().replaceParameter(
            commandContext(), Automation::ClipId(clip->id()), name, Param::Edited, {curve}));
    }
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    QQuickWindow window;
    auto lifetime = std::make_unique<ParamEditorView>();
    auto &panel = *lifetime;
    panel.setDataContext(clip);
    panel.attachQuickPresentation(window.contentItem());
    TestSupport::showQuickEditorWindow(window, {900, 400});
    auto *foreground = ParameterInputs::find(panel, "cbForegroundParam");
    auto *background = ParameterInputs::find(panel, "cbBackgroundParam");
    auto *swap = ParameterInputs::find(panel, "btnSwap");
    auto *canvas = panel.canvasItem();
    QVERIFY(foreground && background && swap && canvas);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto choose = [&](QQuickItem *combo, ParamInfo::Name name) {
        ParameterInputs::choose(panel, *combo, paramUtils->nameFromType(name));
    };
    QQuickWindow otherWindow;
    TestSupport::showQuickEditorWindow(otherWindow, {400, 300});
    if (QTest::currentTestFailed())
        return;
    choose(foreground, ParamInfo::MouthOpening);
    otherWindow.hide();
    ParameterInputs::choose(panel, *background, paramUtils->nameFromType(ParamInfo::Gender),
                            ParameterInputs::ChoiceInput::Pointer);
    if (QTest::currentTestFailed())
        return;
    auto *prompt = ParameterInputs::find(panel, "speakerMixEmptyState");
    QVERIFY(prompt);
    if (withVoice) {
        QVERIFY(prompt->isVisible());
        auto *acknowledge = ParameterInputs::find(prompt, "parameterEmptyStateAction");
        QVERIFY(acknowledge && acknowledge->isVisible() && acknowledge->isEnabled());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          canvas->mapToScene({15, 15}).toPoint());
        QVERIFY(prompt->isVisible());
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(acknowledge->hasActiveFocus());
        QTest::keyClick(&window, Qt::Key_Space);
        QVERIFY(!prompt->isVisible());
        choose(foreground, ParamInfo::Gender);
        choose(foreground, ParamInfo::MouthOpening);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!prompt->isVisible());
    }
    QCOMPARE(panel.viewState().foreground, ParamInfo::MouthOpening);
    QCOMPARE(panel.viewState().background, ParamInfo::Gender);
    auto *shape = ParameterInputs::find(panel, "btnParamShape");
    QVERIFY(shape && shape->isVisible());
    ParameterInputs::click(panel, *shape);
    QCOMPARE(panel.viewState().editMode, ParamEditorEditMode::Shape);
    const auto foregroundText = foreground->property("currentText").toString();
    const auto backgroundText = background->property("currentText").toString();
    QVERIFY(canvas->setViewportScale(2.0, 1.0));
    canvas->setViewportStartTick(0);
    const auto originalImage = ParameterInputs::grabItem(*canvas);
    QVERIFY(!originalImage.isNull());
    ParameterInputs::click(panel, *swap);
    QCOMPARE(panel.viewState().foreground, ParamInfo::Gender);
    QCOMPARE(panel.viewState().background, ParamInfo::MouthOpening);
    QCOMPARE(panel.viewState().editMode, ParamEditorEditMode::Draw);
    QVERIFY(!shape->isVisible());
    QCOMPARE(foreground->property("currentText").toString(), backgroundText);
    QCOMPARE(background->property("currentText").toString(), foregroundText);
    const auto swappedImage = ParameterInputs::grabItem(*canvas);
    QVERIFY(swappedImage != originalImage);
    background->forceActiveFocus();
    QTest::keyClick(ParameterInputs::hostFor(panel, *background), Qt::Key_Home);
    QCOMPARE(panel.viewState().background, ParamInfo::Unknown);
    QVERIFY(ParameterInputs::grabItem(*canvas) != swappedImage);
    ParameterInputs::click(panel, *swap);
    QCOMPARE(panel.viewState().foreground, ParamInfo::Gender);
    QCOMPARE(panel.viewState().background, ParamInfo::Unknown);
    QCOMPARE(foreground->property("currentText").toString(), backgroundText);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());

    ParameterInputs::click(panel, *foreground);
    auto *popup = foreground->property("popup").value<QObject *>();
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *list = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(list && list->window());
    const QPointer<QObject> popupLifetime(popup);
    lifetime.reset();
    QTRY_VERIFY(!popupLifetime || !popupLifetime->property("visible").toBool());
}

void ApplicationGuiTests::parameterAnchorEditingPreviewsAndUsesTheContextMenu() {
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    ParameterEditorFixture editor(clip);
    QVERIFY(editor.foreground);
    QVERIFY(editor.window.isActive() && editor.view.height() > 200);
    QVERIFY(editor.view.setViewportScale(2.0, 1.0));
    editor.view.setViewportStartTick(0);
    editor.view.setEditMode(ParamEditorEditMode::Anchor);
    auto *parameter = clip->params.getParamByName(ParamInfo::MouthOpening);
    QVERIFY(parameter && parameter->curves(Param::Edited).isEmpty());
    auto &runtime = *context->m_coreRuntime;
    Automation::CurveDraftDto initialDraw;
    initialDraw.type = Automation::CurveDraftDto::Type::Draw;
    initialDraw.localStart = 240;
    initialDraw.step = 5;
    initialDraw.values = QList<int>(192, 500);
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), Automation::ClipId(clip->id()),
                                                  ParamInfo::MouthOpening, Param::Edited,
                                                  {initialDraw}));
    const auto curve = [&]() -> const AnchorCurve * {
        for (const auto *item : parameter->curves(Param::Edited)) {
            if (const auto *anchor = dynamic_cast<const AnchorCurve *>(item))
                return anchor;
        }
        return nullptr;
    };
    const auto draw = [&]() -> const DrawCurve * {
        for (const auto *item : parameter->curves(Param::Edited)) {
            if (const auto *drawing = dynamic_cast<const DrawCurve *>(item))
                return drawing;
        }
        return nullptr;
    };
    QVERIFY(draw());
    const auto drawId = draw()->id();
    const auto retainedDraw = *draw();
    const auto verifyDraw = [&] {
        QVERIFY(draw());
        QCOMPARE(draw()->id(), drawId);
        QCOMPARE(*draw(), retainedDraw);
    };
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    auto *viewport = &editor.window;
    const auto idlePoint = QPoint(20, 10);
    TestSupport::hoverWindowAtGlobal(*viewport, viewport->mapToGlobal(idlePoint));
    const auto drawOnlyImage = editor.window.grabWindow();
    QVERIFY(!drawOnlyImage.isNull());
    const auto first = editor.pointFor(480, 200);
    const auto last = editor.pointFor(960, 800);
    QVERIFY(editor.view.boundingRect().contains(first) && editor.view.boundingRect().contains(last));
    const auto begin = [&] {
        TestSupport::hoverWindowAtGlobal(*viewport, viewport->mapToGlobal(first));
        QTest::mouseDClick(viewport, Qt::LeftButton, Qt::NoModifier, first);
        QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, first);
    };
    begin();
    QVERIFY(editSessionManager->hasActiveTransaction());
    QVERIFY(!curve());
    const auto firstPreview = editor.window.grabWindow();
    TestSupport::hoverWindowAtGlobal(*viewport, viewport->mapToGlobal(last));
    const auto segmentPreview = editor.window.grabWindow();
    QCOMPARE(segmentPreview.size(), firstPreview.size());
    QVERIFY(!segmentPreview.isNull() && segmentPreview != firstPreview);
    QCOMPARE(runtime.documentVersion(), before);
    verifyDraw();
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(&editor.window, Qt::Key_Escape);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(!curve());
    QVERIFY(!historyManager->canUndo());
    begin();
    TestSupport::hoverWindowAtGlobal(*viewport, viewport->mapToGlobal(last));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, last);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(curve());
    verifyDraw();
    if (QTest::currentTestFailed())
        return;
    TestSupport::hoverWindowAtGlobal(*viewport, viewport->mapToGlobal(idlePoint));
    QVERIFY(editor.window.grabWindow() != drawOnlyImage);
    const auto nodes = curve()->nodes().toList();
    QCOMPARE(nodes.size(), 2);
    QVERIFY(qAbs(nodes.first()->pos() - 480) <= 4);
    QVERIFY(qAbs(nodes.last()->pos() - 960) <= 4);
    QVERIFY(qAbs(nodes.first()->value() - 200) <= 5);
    QVERIFY(qAbs(nodes.last()->value() - 800) <= 5);
    const auto originalInterpolation = nodes.first()->interpMode();
    const auto selectedInterpolation =
        originalInterpolation == AnchorNode::Linear ? AnchorNode::Hermite : AnchorNode::Linear;
    const auto beforeDrag = runtime.documentVersion();
    const auto contentBeforeDrag = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undoBeforeDrag = historyManager->nextUndoEntry();
    const auto movedPosition = editor.pointFor(720, 450);
    QVERIFY(editor.view.boundingRect().contains(movedPosition));
    bool dragPressed = false;
    const auto startDrag = [&] {
        TestSupport::hoverWindowAtGlobal(*viewport, viewport->mapToGlobal(first));
        QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, first);
        dragPressed = true;
        const auto selectedImage = editor.window.grabWindow();
        editor.moveWithButton(movedPosition);
        QVERIFY(editSessionManager->hasActiveTransaction());
        QCOMPARE(runtime.documentVersion(), beforeDrag);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDrag);
        QCOMPARE(historyManager->nextUndoEntry(), undoBeforeDrag);
        QVERIFY(editor.window.grabWindow() != selectedImage);
    };
    const auto releaseDrag = qScopeGuard([&] {
        if (dragPressed)
            QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, movedPosition);
    });
    startDrag();
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(&editor.window, Qt::Key_Escape);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, movedPosition);
    dragPressed = false;
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(runtime.documentVersion(), beforeDrag);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDrag);
    QCOMPARE(historyManager->nextUndoEntry(), undoBeforeDrag);
    startDrag();
    if (QTest::currentTestFailed())
        return;
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, movedPosition);
    dragPressed = false;
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(runtime.documentVersion().revision, beforeDrag.revision + 1);
    QVERIFY(curve());
    const auto movedNodes = curve()->nodes().toList();
    QCOMPARE(movedNodes.size(), 2);
    QVERIFY(qAbs(movedNodes.first()->pos() - 720) <= 4);
    QVERIFY(qAbs(movedNodes.first()->value() - 450) <= 5);
    QVERIFY(qAbs(movedNodes.last()->pos() - 960) <= 4);
    QVERIFY(qAbs(movedNodes.last()->value() - 800) <= 5);
    verifyDraw();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDrag);
    QCOMPARE(historyManager->nextUndoEntry(), undoBeforeDrag);
    QVERIFY(curve());
    const auto label = ParamEditorCanvas::tr(
        selectedInterpolation == AnchorNode::Linear ? "Linear" : "Hermite");
    TestSupport::hoverWindowAtGlobal(*viewport, viewport->mapToGlobal(first));
    QContextMenuEvent contextMenu(QContextMenuEvent::Mouse, first, viewport->mapToGlobal(first));
    QApplication::sendEvent(viewport, &contextMenu);
    {
        const auto close = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        // A popup can deactivate its editor while the menu remains open.
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(&editor.window, &deactivate);
        auto *choice = TestSupport::editorContextAction(*menu, label);
        QVERIFY(choice && choice->isEnabled() && choice->window());
        auto *command = qvariant_cast<QAction *>(choice->property("modelAction"));
        QVERIFY(command);
        QSignalSpy activated(command, &QAction::triggered);
        TestSupport::clickEditorContextAction(choice);
        QTRY_COMPARE(activated.size(), 1);
    }
    QVERIFY(curve());
    QCOMPARE(curve()->nodes().toList().first()->interpMode(), selectedInterpolation);
    verifyDraw();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(curve());
    QCOMPARE(curve()->nodes().toList().first()->interpMode(), originalInterpolation);
    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(!curve());
    verifyDraw();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    TestSupport::hoverWindowAtGlobal(*viewport, viewport->mapToGlobal(idlePoint));
    QCOMPARE(editor.window.grabWindow(), drawOnlyImage);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(clip->params.getParamByName(ParamInfo::Tension)->curves(Param::Edited).isEmpty());
    editor.window.requestActivate();
    QTRY_VERIFY(editor.window.isActive());
    begin();
    QVERIFY(editSessionManager->hasActiveTransaction());
    QEvent deactivate(QEvent::WindowDeactivate);
    QApplication::sendEvent(&editor.window, &deactivate);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(!curve());
    QVERIFY(!historyManager->canUndo());
    verifyDraw();
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
}

void ApplicationGuiTests::switchingToSpeakerMixCancelsTheCurveStroke() {
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    ParameterEditorFixture editor(clip);
    QVERIFY(editor.view.setViewportScale(1.0, 1.0));
    editor.view.setViewportStartTick(0);
    historyManager->reset();
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const auto start = editor.pointFor(480, 500);
    const auto end = editor.pointFor(960, 500);
    QTest::mousePress(&editor.window, Qt::LeftButton, {}, start);
    editor.moveWithButton(end);
    QVERIFY(editSessionManager->hasActiveTransaction());
    editor.view.setForeground(ParamInfo::SpeakerMix,
                              *paramUtils->getPropertiesByName(ParamInfo::SpeakerMix));
    QTest::mouseRelease(&editor.window, Qt::LeftButton, {}, end);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(!editor.view.setValueViewport(0.5, 2));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QVERIFY(!historyManager->canUndo());

    editor.view.setForeground(ParamInfo::MouthOpening, editor.foregroundProperties);
    QVERIFY(editor.view.setValueViewport(0.5, 2));
    QTest::mousePress(&editor.window, Qt::LeftButton, {}, start);
    editor.moveWithButton(end);
    QTest::mouseRelease(&editor.window, Qt::LeftButton, {}, end);
    QVERIFY(!clip->params.getParamByName(ParamInfo::MouthOpening)->curves(Param::Edited).isEmpty());
    QVERIFY(context->m_coreRuntime->history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
}
