#include "tst_application_gui.h"
#include "QuickParameterInputs.h"
#include "../TestSupport/QuickEditorWindow.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/Utils/ParamUtils.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorGraphicsView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/PointerEvents.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/VoicebankFixture.h"

#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>

#include <QApplication>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QContextMenuEvent>
#include <QTouchEvent>
#include <QtTest/QTest>

#include <algorithm>

namespace {
    SingingClip *defaultSingingClip(AppModel &model) {
        for (const auto *track : model.tracks()) {
            for (auto *clip : track->clips()) {
                if (auto *singing = dynamic_cast<SingingClip *>(clip))
                    return singing;
            }
        }
        return nullptr;
    }

    int valueAt(const QList<DrawCurve *> &curves, int tick) {
        for (const auto *curve : curves) {
            if (curve->localStart() <= tick && tick < curve->localEndTick())
                return curve->values().at((tick - curve->localStart()) / curve->step);
        }
        return -1;
    }

    struct ParameterEditorFixture {
        explicit ParameterEditorFixture(SingingClip *clip)
            : view(foregroundProperties, backgroundProperties, window.contentItem()),
              foreground(view.foregroundLayer()) {
            view.setForeground(ParamInfo::MouthOpening, foregroundProperties);
            view.setDataContext(clip);
            view.setEditMode(ParamEditorEditMode::Draw);
            view.setSize({900, 300});
            TestSupport::showQuickEditorWindow(window, {900, 300});
            view.forceActiveFocus();
        }

        ~ParameterEditorFixture() {
            view.setDataContext(nullptr);
            QCursor::setPos(originalCursor);
        }

        QPoint pointFor(int tick, double value) const {
            const auto visible = view.visibleRect();
            const auto ratio = (tick - view.startTick()) / (view.endTick() - view.startTick());
            return QPointF(ratio * visible.width(),
                           foreground->sceneYForValue(value) - visible.top()).toPoint();
        }

        void moveWithButton(const QPoint &position, Qt::MouseButton button = Qt::LeftButton) {
            QMouseEvent event(QEvent::MouseMove, QPointF(position),
                              QPointF(window.mapToGlobal(position)), Qt::NoButton, button,
                              Qt::NoModifier);
            QApplication::sendEvent(&window, &event);
        }

        MouthOpeningParamProperties foregroundProperties;
        TensionParamProperties backgroundProperties;
        QQuickWindow window;
        ParamEditorGraphicsView view;
        ParamCurveModel *foreground;
        const QPoint originalCursor = QCursor::pos();
    };
}

void ApplicationGuiTests::parameterQuickWindowDrawsAndUndoesAStroke() {
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    auto &runtime = *context->m_coreRuntime;
    MouthOpeningParamProperties foreground;
    TensionParamProperties background;
    QQuickWindow window;
    window.resize(800, 260);
    auto *item = new ParamEditorItem(foreground, background, window.contentItem());
    item->setSize(window.size());
    item->setForeground(ParamInfo::MouthOpening, foreground);
    item->setDataContext(clip);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(item->setViewportScale(2, 1));
    item->setViewportStartTick(clip->start());
    const auto at = [&](double tick, double value) {
        const double x = (clip->start() + tick - item->startTick()) * item->width() /
                         (item->endTick() - item->startTick());
        return QPoint(qRound(x), qRound(item->foregroundLayer()->sceneYForValue(value)));
    };
    const auto start = at(240, 350), end = at(720, 720);
    QVERIFY(item->contains(start) && item->contains(end));
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    auto *parameter = clip->params.getParamByName(ParamInfo::MouthOpening);
    QVERIFY(parameter && parameter->curves(Param::Edited).isEmpty());
    const auto empty = window.grabWindow();
    QVERIFY(!empty.isNull());
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(&window, end);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QVERIFY(parameter->curves(Param::Edited).isEmpty());
    QVERIFY(window.grabWindow() != empty);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, end);
    QCOMPARE(parameter->curves(Param::Edited).size(), 1);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    const auto *drawn = dynamic_cast<const DrawCurve *>(parameter->curves(Param::Edited).first());
    QVERIFY(drawn);
    QCOMPARE(drawn->localStart(), 240);
    QCOMPARE(drawn->localEndTick(), 720);
    QVERIFY(drawn->values().first() < drawn->values().last());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QCOMPARE(window.grabWindow(), empty);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(&window, end);
    QVERIFY(editSessionManager->hasActiveTransaction());
    delete item;
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, end);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
}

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

    ClipEditorView editor;
    editor.attachQuickContent(&dockedSlot);
    docked.show();
    QVERIFY(QTest::qWaitForWindowExposed(&docked));
    docked.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &docked);
    const auto *empty = ParameterInputs::find(&dockedSlot, QStringLiteral("clipEditorPlaceholder"));
    QVERIFY(empty && empty->isVisible() && !empty->property("text").toString().isEmpty());

    appStatus->activeClipId = clip->id();
    QVERIFY(editor.hasActiveSingingClip());
    QVERIFY(!empty->isVisible());
    QVERIFY(editor.setRegionVisibility(true, true));
    auto *graphics = editor.findChild<ParamEditorGraphicsView *>();
    QVERIFY(graphics);
    auto *canvas = graphics->canvasItem();
    QTRY_VERIFY(canvas->window() == &docked && canvas->height() > 80);

    auto *grip = ParameterInputs::find(&dockedSlot, QStringLiteral("pianoParameterDivider"));
    QVERIFY(grip);
    const auto point = [](const QQuickItem &item) {
        return item.mapToScene(item.boundingRect().center()).toPoint();
    };
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const auto panelHeight = canvas->height();
    const auto divider = point(*grip);
    const auto dockedSize = dockedSlot.size();
    dockedSlot.setHeight(dockedSize.height() + 40);
    QTRY_COMPARE(point(*grip).y(), divider.y() + 40);
    QCOMPARE(canvas->height(), panelHeight);
    dockedSlot.setSize(dockedSize);
    QTRY_COMPARE(point(*grip), divider);

    const auto raisedDivider = divider - QPoint(0, 42);
    QTest::mousePress(&docked, Qt::LeftButton, Qt::NoModifier, divider);
    QTest::mouseMove(&docked, raisedDivider);
    QTRY_VERIFY(canvas->height() > panelHeight);
    QTest::mouseRelease(&docked, Qt::LeftButton, Qt::NoModifier, raisedDivider);
    const auto resizedHeight = canvas->height();
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QVERIFY(!editSessionManager->hasActiveTransaction());

    QVERIFY(editor.setParameterForeground(ParamInfo::Tension));
    QVERIFY(editor.setParameterBackground(ParamInfo::MouthOpening));
    auto *swap = ParameterInputs::find(&dockedSlot, QStringLiteral("btnSwap"));
    QVERIFY(swap);
    QTRY_VERIFY(swap->isVisible() && !swap->size().isEmpty());
    QTest::mouseClick(&docked, Qt::LeftButton, Qt::NoModifier, point(*swap));
    QCOMPARE(editor.parameterViewState().foreground, ParamInfo::MouthOpening);
    QCOMPARE(editor.parameterViewState().background, ParamInfo::Tension);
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
    QTRY_VERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    detached.show();
    QVERIFY(QTest::qWaitForWindowExposed(&detached));
    detached.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &detached);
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

    appStatus->activeClipId = -1;
    QVERIFY(!editor.hasActiveSingingClip());
    auto *detachedEmpty = ParameterInputs::find(&detachedSlot, QStringLiteral("clipEditorPlaceholder"));
    QVERIFY(detachedEmpty && detachedEmpty->isVisible());
    appStatus->activeClipId = clip->id();
    QVERIFY(editor.hasActiveSingingClip());
    QTRY_COMPARE(canvas->window(), &detached);
    QCOMPARE(editor.parameterViewState().foreground, ParamInfo::MouthOpening);
    editor.attachQuickContent(nullptr);
    QVERIFY(!canvas->window());

    QVERIFY(editor.setRegionVisibility(false, true));
    editor.attachQuickContent(&dockedSlot);
    QCOMPARE(canvas->window(), &docked);
    auto *piano = ParameterInputs::find(&dockedSlot, QStringLiteral("pianoRollScene"));
    QVERIFY(piano && !piano->isVisible());
    QTRY_VERIFY(canvas->isVisible());
    QCOMPARE(editor.parameterViewState().foreground, ParamInfo::MouthOpening);
}

void ApplicationGuiTests::parameterSelectorClosesWithItsEditor() {
    QQuickWindow host;
    auto editor = std::make_unique<ParamEditorView>();
    editor->attachQuickPresentation(host.contentItem());
    TestSupport::showQuickEditorWindow(host, {600, 300});
    auto *field = ParameterInputs::find(*editor, "cbForegroundParam");
    QVERIFY(field);
    ParameterInputs::click(*editor, *field);
    auto *popup = field->property("popup").value<QObject *>();
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *list = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(list && list->window());
    QPointer<QQuickWindow> window = list->window();
    editor.reset();
    QTRY_VERIFY(!window || !window->isVisible());
}

void ApplicationGuiTests::parameterSelectorAcceptsKeysAfterActivatingItsWindow() {
    QQuickWindow window;
    ParamEditorView panel;
    panel.attachQuickPresentation(window.contentItem());
    TestSupport::showQuickEditorWindow(window, {600, 300});

    QQuickWindow otherWindow;
    otherWindow.show();
    otherWindow.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &otherWindow);

    auto *field = ParameterInputs::find(panel, "cbForegroundParam");
    QVERIFY(field);
    ParameterInputs::click(panel, *field);
    auto *popup = field->property("popup").value<QObject *>();
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("visible").toBool() && field->hasActiveFocus());
    auto *host = ParameterInputs::hostFor(panel, *field);
    QVERIFY(host);
    QTest::keyClick(host, Qt::Key_End);
    QTest::keyClick(host, Qt::Key_Return);
    QCOMPARE(panel.viewState().foreground, ParamInfo::SpeakerMix);
    QTRY_VERIFY(!popup->property("visible").toBool());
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
    ParamEditorView panel;
    panel.setDataContext(clip);
    panel.attachQuickPresentation(window.contentItem());
    TestSupport::showQuickEditorWindow(window, {900, 400});
    auto *foreground = ParameterInputs::find(panel, "cbForegroundParam");
    auto *background = ParameterInputs::find(panel, "cbBackgroundParam");
    auto *swap = ParameterInputs::find(panel, "btnSwap");
    auto *canvas = panel.findChild<ParamEditorGraphicsView *>();
    QVERIFY(foreground && background && swap && canvas);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto choose = [&](QQuickItem *combo, ParamInfo::Name name) {
        ParameterInputs::choose(panel, *combo, paramUtils->nameFromType(name));
    };
    choose(foreground, ParamInfo::MouthOpening);
    ParameterInputs::choose(panel, *background, paramUtils->nameFromType(ParamInfo::Gender),
                            ParameterInputs::ChoiceInput::Pointer);
    if (QTest::currentTestFailed())
        return;
    auto *prompt = ParameterInputs::find(panel, "speakerMixEmptyState");
    QVERIFY(prompt);
    if (withVoice) {
        QTRY_VERIFY(prompt->isVisible());
        auto *acknowledge = ParameterInputs::find(prompt, "parameterEmptyStateAction");
        QVERIFY(acknowledge && acknowledge->isVisible() && acknowledge->isEnabled());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          canvas->mapToScene({15, 15}).toPoint());
        QVERIFY(prompt->isVisible());
        QCOMPARE(runtime.documentVersion(), before);
        QTRY_VERIFY(acknowledge->hasActiveFocus());
        QTest::keyClick(&window, Qt::Key_Space);
        QTRY_VERIFY(!prompt->isVisible());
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
}

void ApplicationGuiTests::parameterAnchorEditingPreviewsAndUsesTheContextMenu() {
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    ParameterEditorFixture editor(clip);
    QVERIFY(editor.foreground);
    QTRY_VERIFY(editor.view.isActiveWindow() && editor.view.canvasItem()->height() > 200);
    QVERIFY(editor.view.setViewportScale(2.0, 1.0));
    editor.view.setViewportStartTick(0);
    editor.view.setEditMode(ParamEditorEditMode::Anchor);
    QCoreApplication::processEvents();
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
    QTRY_VERIFY(!editor.window.grabWindow().isNull() &&
                editor.window.grabWindow() != firstPreview);
    const auto segmentPreview = editor.window.grabWindow();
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
    QTRY_VERIFY(editor.window.grabWindow() != drawOnlyImage);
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
        QTRY_VERIFY(editor.window.grabWindow() != selectedImage);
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
    const auto label = ParamEditorGraphicsView::tr(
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
        QTest::mouseMove(choice->window(), TestSupport::quickCenter(choice));
        QTRY_VERIFY(choice->property("highlighted").toBool());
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
    QTRY_COMPARE(editor.window.grabWindow(), drawOnlyImage);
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

void ApplicationGuiTests::parameterStrokeCommitsOnceAndUndoRestoresView_data() {
    QTest::addColumn<bool>("traceOriginal");
    QTest::addColumn<bool>("useTouch");
    QTest::newRow("draw-from-mouse-input") << false << false;
    QTest::newRow("trace-the-original-parameter") << true << false;
    QTest::newRow("draw-from-touch-input") << false << true;
}

void ApplicationGuiTests::parameterStrokeCommitsOnceAndUndoRestoresView() {
    QFETCH(bool, traceOriginal);
    QFETCH(bool, useTouch);
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    auto &runtime = *context->m_coreRuntime;
    Automation::CurveDraftDto source;
    if (traceOriginal) {
        source.localStart = 240;
        source.step = 5;
        for (int tick = 240; tick < 1200; tick += source.step)
            source.values.append(tick < 720 ? 200 : 800);
        QVERIFY(runtime.parameters().replaceParameter(
            commandContext(), Automation::ClipId(clip->id()), ParamInfo::MouthOpening,
            Param::Original, {source}));
    }
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    ParameterEditorFixture editor(clip);
    editor.view.setEditMode(traceOriginal ? ParamEditorEditMode::Trace : ParamEditorEditMode::Draw);
    QVERIFY(editor.foreground);
    QTRY_VERIFY(editor.view.isVisible() && editor.view.canvasItem()->height() > 200);
    QVERIFY(editor.view.setViewportScale(1.0, 1.0));
    editor.view.setViewportStartTick(0);
    QCoreApplication::processEvents();
    auto *parameter = clip->params.getParamByName(ParamInfo::MouthOpening);
    QVERIFY(parameter);
    QVERIFY(parameter->curves(Param::Edited).isEmpty());
    QVERIFY(editor.foreground->editedCurves().isEmpty());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto press = editor.pointFor(480, 500);
    const auto release = editor.pointFor(960, 500);
    QVERIFY(editor.view.boundingRect().contains(press));
    QVERIFY(editor.view.boundingRect().contains(release));
    QSignalSpy started(editor.foreground, &ParamCurveModel::editStarted);
    QSignalSpy committed(editor.foreground, &ParamCurveModel::editCommitted);

    const auto previousFingerDrawing = appOptions->general()->drawParamWithFinger;
    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(&editor.window, device, false);
    bool touchPressed = false;
    const auto restoreInput = qScopeGuard([&] {
        if (touchPressed) {
            QTouchEvent cancel(QEvent::TouchCancel, device);
            QApplication::sendEvent(&editor.window, &cancel);
            touch.release(0, release).commit();
        }
        appOptions->general()->drawParamWithFinger = previousFingerDrawing;
    });
    if (useTouch) {
        appOptions->general()->drawParamWithFinger = true;
        touch.press(0, press).commit();
        touchPressed = true;
        touch.move(0, release).commit();
    } else {
        QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, press);
        editor.moveWithButton(release);
    }
    QTRY_VERIFY(!editor.foreground->editedCurves().isEmpty());
    QCOMPARE(started.count(), 1);
    QCOMPARE(committed.count(), 0);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::Param);
    QVERIFY(parameter->curves(Param::Edited).isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    if (useTouch) {
        // A preference change applies to the next gesture, not the in-flight edit.
        appOptions->general()->drawParamWithFinger = false;
        touch.release(0, release).commit();
        touchPressed = false;
    } else {
        QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, release);
    }
    QTRY_COMPARE(parameter->curves(Param::Edited).size(), 1);
    QCOMPARE(committed.count(), 1);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
    const auto *curve = dynamic_cast<const DrawCurve *>(parameter->curves(Param::Edited).first());
    QVERIFY(curve);
    QCOMPARE(curve->localStart(), 480);
    QCOMPARE(curve->localEndTick(), 960);
    for (int index = 0; index < curve->values().size(); ++index) {
        const auto tick = curve->localStart() + index * curve->step;
        QCOMPARE(curve->values().at(index), traceOriginal ? (tick < 720 ? 200 : 800) : 500);
    }
    if (traceOriginal) {
        const auto *original =
            dynamic_cast<const DrawCurve *>(parameter->curves(Param::Original).first());
        QVERIFY(original);
        QCOMPARE(original->localStart(), source.localStart);
        QCOMPARE(original->step, source.step);
        QCOMPARE(original->values(), source.values);
    }
    const auto committedValues = curve->values();
    const auto committedStep = curve->step;
    const auto committedModel = TestSupport::projectSnapshot(*context->m_appModel);
    QCOMPARE(editor.foreground->editedCurves().size(), 1);
    QCOMPARE(editor.foreground->editedCurves().first()->localStart(), curve->localStart());
    QCOMPARE(editor.foreground->editedCurves().first()->values(), committedValues);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(historyManager->canUndo());
    QVERIFY(!historyManager->isOnSavePoint());

    QVERIFY(runtime.history().undo(commandContext()));
    QTRY_VERIFY(parameter->curves(Param::Edited).isEmpty());
    QTRY_VERIFY(editor.foreground->editedCurves().isEmpty());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    QVERIFY(historyManager->isOnSavePoint());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);

    if (useTouch) {
        const auto beforeNavigation = runtime.documentVersion();
        const auto initialScroll = editor.view.horizontalBarValue();
        QSignalSpy panRequested(&editor.window, &ParamEditorGraphicsView::horizontalPanRequested);
        touch.press(0, press).commit();
        touchPressed = true;
        touch.release(0, press).commit();
        touchPressed = false;
        QCOMPARE(started.count(), 1);
        QCOMPARE(committed.count(), 1);
        QVERIFY(panRequested.isEmpty());
        QVERIFY(!editSessionManager->hasActiveTransaction());

        const auto panEnd = press + QPoint(-90, 0);
        QVERIFY(editor.view.boundingRect().contains(panEnd));
        touch.press(0, press).commit();
        touchPressed = true;
        touch.move(0, press + QPoint(-30, 0)).commit();
        touch.move(0, panEnd).commit();
        QTRY_VERIFY(!panRequested.isEmpty());
        double panPixels = 0;
        for (const auto &arguments : panRequested)
            panPixels += arguments.first().toDouble();
        QCOMPARE(panPixels, double(panEnd.x() - press.x()));
        QTouchEvent cancel(QEvent::TouchCancel, device);
        QApplication::sendEvent(&editor.window, &cancel);
        touch.release(0, panEnd).commit();
        touchPressed = false;
        QCOMPARE(editor.view.horizontalBarValue(), initialScroll);
        QCOMPARE(started.count(), 1);
        QCOMPARE(committed.count(), 1);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(runtime.documentVersion(), beforeNavigation);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(historyManager->canRedo());
        QVERIFY(historyManager->isOnSavePoint());
    }

    QVERIFY(runtime.history().redo(commandContext()));
    QTRY_COMPARE(parameter->curves(Param::Edited).size(), 1);
    const auto *restored =
        dynamic_cast<const DrawCurve *>(parameter->curves(Param::Edited).first());
    QVERIFY(restored);
    QCOMPARE(restored->localStart(), 480);
    QCOMPARE(restored->step, committedStep);
    QCOMPARE(restored->values(), committedValues);
    QCOMPARE(editor.foreground->editedCurves().first()->values(), committedValues);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), committedModel);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 3);
}

void ApplicationGuiTests::parameterStrokeInterruptionPreservesDocumentAndAllowsRetry_data() {
    QTest::addColumn<bool>("eraseStroke");
    QTest::addColumn<bool>("penEraser");
    QTest::newRow("draw-over-existing-curve") << false << false;
    QTest::newRow("right-button-erases-a-local-range") << true << false;
    QTest::newRow("pen-eraser-loses-window-activation") << true << true;
}

void ApplicationGuiTests::parameterStrokeInterruptionPreservesDocumentAndAllowsRetry() {
    QFETCH(bool, eraseStroke);
    QFETCH(bool, penEraser);
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    ParameterEditorFixture editor(clip);
    QVERIFY(editor.foreground);
    QTRY_VERIFY(editor.view.isVisible() && editor.view.canvasItem()->height() > 200);
    QVERIFY(editor.view.setViewportScale(1.0, 1.0));
    editor.view.setViewportStartTick(0);
    QCoreApplication::processEvents();
    auto *parameter = clip->params.getParamByName(ParamInfo::MouthOpening);
    QVERIFY(parameter);
    const auto press = editor.pointFor(480, 500);
    const auto release = editor.pointFor(960, 500);
    QVERIFY(editor.view.boundingRect().contains(press));
    QVERIFY(editor.view.boundingRect().contains(release));
    QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, press);
    editor.moveWithButton(release);
    QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, release);
    QTRY_COMPARE(parameter->curves(Param::Edited).size(), 1);
    const auto *baseline =
        dynamic_cast<const DrawCurve *>(parameter->curves(Param::Edited).first());
    QVERIFY(baseline);
    const auto baselineValues = baseline->values();
    const auto baselineStart = baseline->localStart();
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *historyEntry = historyManager->nextUndoEntry();
    QVERIFY(historyEntry);
    QSignalSpy committed(editor.foreground, &ParamCurveModel::editCommitted);
    QSignalSpy discarded(editor.foreground, &ParamCurveModel::editDiscarded);

    const auto overwriteStart = editor.pointFor(600, 750);
    const auto overwriteEnd = editor.pointFor(840, 750);
    const auto sceneY = editor.view.mapToScene(overwriteEnd).y();
    // Integer mouse coordinates round the requested value to the nearest display pixel.
    const auto valuePerPixel = qAbs(editor.foreground->valueAtSceneY(sceneY + 1) -
                                    editor.foreground->valueAtSceneY(sceneY));
    const auto matchesStrokeValue = [&](int value) {
        return eraseStroke ? value == -1 : qAbs(value - 750) <= valuePerPixel;
    };
    const auto button = eraseStroke ? Qt::RightButton : Qt::LeftButton;
    const QPointingDevice device(
        QStringLiteral("Fixture parameter pen"), 1002, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Eraser,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
    const auto deactivate = [&] {
        QEvent event(QEvent::WindowDeactivate);
        QApplication::sendEvent(&editor.window, &event);
    };
    const auto cleanup = qScopeGuard(deactivate);
    const auto pressAndMove = [&] {
        if (penEraser) {
            QVERIFY(TestSupport::sendTabletEvent(editor.window, device,
                                                 QEvent::TabletPress, overwriteStart, 0.7,
                                                 Qt::LeftButton, Qt::LeftButton));
            QVERIFY(TestSupport::sendTabletEvent(editor.window, device,
                                                 QEvent::TabletMove, overwriteEnd, 0.7,
                                                 Qt::NoButton, Qt::LeftButton));
        } else {
            QTest::mousePress(&editor.window, button, Qt::NoModifier, overwriteStart);
            editor.moveWithButton(overwriteEnd, button);
        }
    };
    const auto releaseStroke = [&] {
        if (penEraser) {
            QVERIFY(TestSupport::sendTabletEvent(editor.window, device,
                                                 QEvent::TabletRelease, overwriteEnd, 0.0,
                                                 Qt::LeftButton, Qt::NoButton));
        } else {
            QTest::mouseRelease(&editor.window, button, Qt::NoModifier, overwriteEnd);
        }
    };
    const auto normalMouseStillDraws = [&] {
        const auto beforeMouse = runtime.documentVersion();
        QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, overwriteStart);
        editor.moveWithButton(overwriteEnd);
        QVERIFY(qAbs(valueAt(editor.foreground->editedCurves(), 720) - 750) <= valuePerPixel);
        QTest::keyClick(&editor.window, Qt::Key_Escape);
        QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, overwriteEnd);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(runtime.documentVersion(), beforeMouse);
        QCOMPARE(historyManager->nextUndoEntry(), historyEntry);
    };
    pressAndMove();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(editSessionManager->hasActiveTransaction());
    QVERIFY(editor.foreground->editedCurves().first()->values() != baselineValues);
    QVERIFY(matchesStrokeValue(valueAt(editor.foreground->editedCurves(), 720)));
    QCOMPARE(valueAt(editor.foreground->editedCurves(), 500), 500);
    QCOMPARE(valueAt(editor.foreground->editedCurves(), 940), 500);
    QCOMPARE(baseline->values(), baselineValues);
    QCOMPARE(runtime.documentVersion(), before);

    if (penEraser) {
        deactivate();
    } else {
        QTest::keyClick(&editor.window, Qt::Key_Escape);
        releaseStroke();
    }
    QCOMPARE(discarded.count(), 1);
    QCOMPARE(committed.count(), 0);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
    QCOMPARE(editor.foreground->editedCurves().size(), 1);
    QCOMPARE(editor.foreground->editedCurves().first()->localStart(), baselineStart);
    QCOMPARE(editor.foreground->editedCurves().first()->values(), baselineValues);
    QCOMPARE(parameter->curves(Param::Edited).size(), 1);
    QCOMPARE(parameter->curves(Param::Edited).first(), baseline);
    QCOMPARE(baseline->values(), baselineValues);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(historyManager->nextUndoEntry(), historyEntry);
    QVERIFY(historyManager->canUndo());
    QVERIFY(!historyManager->canRedo());

    if (penEraser) {
        normalMouseStillDraws();
        if (QTest::currentTestFailed())
            return;
    }
    pressAndMove();
    if (QTest::currentTestFailed())
        return;
    releaseStroke();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(committed.count(), 1);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    const auto edited = AppModelUtils::getDrawCurves(parameter->curves(Param::Edited));
    QVERIFY(matchesStrokeValue(valueAt(edited, 720)));
    QCOMPARE(valueAt(edited, 500), 500);
    QCOMPARE(valueAt(edited, 940), 500);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(historyManager->nextUndoEntry(), historyEntry);
    QCOMPARE(editor.foreground->editedCurves().size(), 1);
    QCOMPARE(editor.foreground->editedCurves().first()->values(), baselineValues);
    if (penEraser)
        normalMouseStillDraws();
}

void ApplicationGuiTests::parameterTransformGesturesCommitAndCancel_data() {
    QTest::addColumn<ParamEditorEditMode>("mode");
    QTest::newRow("shape") << ParamEditorEditMode::Shape;
    QTest::newRow("scale") << ParamEditorEditMode::Scale;
}

void ApplicationGuiTests::parameterTransformGesturesCommitAndCancel() {
    QFETCH(ParamEditorEditMode, mode);
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    auto &runtime = *context->m_coreRuntime;
    Automation::CurveDraftDto draft;
    draft.type = Automation::CurveDraftDto::Type::Draw;
    draft.localStart = 240;
    draft.step = 5;
    for (int tick = 240; tick < 1200; tick += draft.step)
        draft.values.append(tick >= 600 && tick < 840 ? 600 : 300);
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), Automation::ClipId(clip->id()),
                                                  ParamInfo::MouthOpening, Param::Edited, {draft}));
    auto *parameter = clip->params.getParamByName(ParamInfo::MouthOpening);
    QVERIFY(parameter);
    ParameterEditorFixture editor(clip);
    QVERIFY(editor.foreground);
    QTRY_VERIFY(editor.view.isVisible() && editor.view.canvasItem()->height() > 200);
    QVERIFY(editor.view.setViewportScale(1.0, 1.0));
    editor.view.setViewportStartTick(0);
    editor.view.setEditMode(mode);
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto snapshot = [&] {
        QList<DrawCurve> curves;
        for (const auto *curve : parameter->curves(Param::Edited))
            curves.append(*static_cast<const DrawCurve *>(curve));
        return curves;
    };
    const auto baseline = snapshot();
    QCOMPARE(baseline.size(), 1);
    const auto selectRange = [&] {
        const auto start = editor.pointFor(480, 500);
        const auto end = editor.pointFor(960, 500);
        QVERIFY(editor.view.boundingRect().contains(start));
        QVERIFY(editor.view.boundingRect().contains(end));
        QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, start);
        editor.moveWithButton(end);
        QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, end);
        QVERIFY(!editSessionManager->hasActiveTransaction());
    };
    selectRange();
    if (QTest::currentTestFailed())
        return;
    const auto outside = editor.pointFor(1320, 500);
    QVERIFY(editor.view.boundingRect().contains(outside));
    QTest::mouseClick(&editor.window, Qt::LeftButton, Qt::NoModifier, outside);
    const auto reselect = editor.pointFor(720, 500);
    QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, reselect);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, reselect);
    QCOMPARE(snapshot(), baseline);
    selectRange();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QSignalSpy committed(editor.foreground, &ParamCurveModel::editCommitted);
    QSignalSpy discarded(editor.foreground, &ParamCurveModel::editDiscarded);
    const auto press = editor.pointFor(720, 500);
    const auto release = press + QPoint(0, 50);
    QVERIFY(editor.view.boundingRect().contains(release));
    const auto cancelOnFailure = qScopeGuard([&] {
        if (editSessionManager->hasActiveTransaction()) {
            QTest::keyClick(&editor.window, Qt::Key_Escape);
            QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, release);
        }
    });
    QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, press);
    editor.moveWithButton(release);
    QVERIFY(editSessionManager->hasActiveTransaction());
    const auto previewCenter = valueAt(editor.foreground->editedCurves(), 720);
    QVERIFY(previewCenter > 0 && previewCenter < 600);
    QCOMPARE(valueAt(editor.foreground->editedCurves(), 240), 300);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(snapshot(), baseline);
    QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, release);
    QCOMPARE(committed.count(), 1);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    const auto changed = snapshot();
    QVERIFY(changed != baseline);
    QCOMPARE(valueAt(editor.foreground->editedCurves(), 720), previewCenter);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(snapshot(), baseline);
    QCOMPARE(valueAt(editor.foreground->editedCurves(), 720), 600);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(snapshot(), changed);
    QCOMPARE(valueAt(editor.foreground->editedCurves(), 720), previewCenter);

    const auto beforeCancel = runtime.documentVersion();
    const auto *historyEntry = historyManager->nextUndoEntry();
    for (const bool useRightButton : {false, true}) {
        selectRange();
        if (QTest::currentTestFailed())
            return;
        QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, press);
        editor.moveWithButton(release);
        QVERIFY(editSessionManager->hasActiveTransaction());
        QVERIFY(valueAt(editor.foreground->editedCurves(), 720) < previewCenter);
        const auto discardedBefore = discarded.count();
        if (useRightButton)
            QTest::mouseClick(&editor.window, Qt::RightButton, Qt::NoModifier, release);
        else
            QTest::keyClick(&editor.window, Qt::Key_Escape);
        QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, release);
        QCOMPARE(discarded.count(), discardedBefore + 1);
        QCOMPARE(committed.count(), 1);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(snapshot(), changed);
        QCOMPARE(valueAt(editor.foreground->editedCurves(), 720), previewCenter);
        QCOMPARE(runtime.documentVersion(), beforeCancel);
        QCOMPARE(historyManager->nextUndoEntry(), historyEntry);
    }
}

void ApplicationGuiTests::parameterTransformHandlesControlTheTransitionRange() {
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    auto &runtime = *context->m_coreRuntime;
    Automation::CurveDraftDto draft;
    draft.localStart = 240;
    draft.step = 5;
    draft.values = QList<int>(192, 600);
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), Automation::ClipId(clip->id()),
                                                  ParamInfo::MouthOpening, Param::Edited, {draft}));
    ParameterEditorFixture editor(clip);
    QVERIFY(editor.foreground);
    QTRY_VERIFY(editor.view.isActiveWindow() && editor.view.canvasItem()->height() > 200);
    QVERIFY(editor.view.setViewportScale(1.0, 1.0));
    editor.view.setViewportStartTick(0);
    editor.view.setEditMode(ParamEditorEditMode::Scale);
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto baseline = TestSupport::projectSnapshot(*context->m_appModel);
    QSignalSpy committed(editor.foreground, &ParamCurveModel::editCommitted);
    const auto dragRange = [&](int fromTick, int toTick) {
        const auto start = editor.pointFor(fromTick, 500);
        const auto end = editor.pointFor(toTick, 500);
        QVERIFY(editor.view.boundingRect().contains(start));
        QVERIFY(editor.view.boundingRect().contains(end));
        QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, start);
        editor.moveWithButton(end);
        QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, end);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), baseline);
        QVERIFY(committed.isEmpty());
    };
    dragRange(480, 960);
    if (QTest::currentTestFailed())
        return;
    const auto selectionImage = editor.window.grabWindow();
    // The default 60 ms shoulders span 55 ticks at 120 BPM.
    // Collapse and reopen each shoulder before moving the core boundaries.
    for (const auto [from, to] :
         {qMakePair(425, 480), qMakePair(480, 360), qMakePair(360, 425), qMakePair(1015, 960),
          qMakePair(960, 1080), qMakePair(1080, 1015), qMakePair(425, 360), qMakePair(480, 600),
          qMakePair(1015, 1080), qMakePair(960, 840)}) {
        dragRange(from, to);
        if (QTest::currentTestFailed())
            return;
    }
    QVERIFY(editor.window.grabWindow() != selectionImage);
    const auto top = editor.view.visibleRect().top();
    const QPoint handle(editor.pointFor(720, 500).x(),
                        qRound(top + 20 - editor.view.visibleRect().top()));
    const auto end = handle + QPoint(0, 50);
    QVERIFY(editor.view.boundingRect().contains(handle));
    QVERIFY(editor.view.boundingRect().contains(end));
    const auto cancel = qScopeGuard([&] {
        if (editSessionManager->hasActiveTransaction()) {
            QTest::keyClick(&editor.window, Qt::Key_Escape);
            QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, end);
        }
    });
    QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, handle);
    editor.moveWithButton(end);
    QVERIFY(editSessionManager->hasActiveTransaction());
    const auto &preview = editor.foreground->editedCurves();
    const auto coreValue = valueAt(preview, 720);
    QVERIFY(coreValue > 0 && coreValue < 600);
    QCOMPARE(valueAt(preview, 300), 600);
    // Moving a core boundary carries its existing shoulder width.
    QCOMPARE(valueAt(preview, 420), 600);
    QVERIFY(valueAt(preview, 540) > coreValue && valueAt(preview, 540) < 600);
    QVERIFY(valueAt(preview, 900) > coreValue && valueAt(preview, 900) < 600);
    QCOMPARE(valueAt(preview, 1020), 600);
    QCOMPARE(valueAt(preview, 1140), 600);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), baseline);
    QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, end);
    QCOMPARE(committed.size(), 1);
    QCOMPARE(valueAt(editor.foreground->editedCurves(), 720), coreValue);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), baseline);
    QCOMPARE(valueAt(editor.foreground->editedCurves(), 720), 600);
    QVERIFY(!historyManager->canUndo());
}
