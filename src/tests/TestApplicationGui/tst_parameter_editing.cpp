#include "tst_application_gui.h"
#include "ParameterEditorFixture.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/Utils/ParamUtils.h"
#include "Modules/Inference/EditSessionManager.h"
#include "../TestSupport/PointerEvents.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>

#include <QApplication>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTouchEvent>
#include <QtTest/QTest>

#include <algorithm>

using ParameterInputs::defaultSingingClip;
using ParameterInputs::ParameterEditorFixture;

namespace {
    int valueAt(const QList<DrawCurve *> &curves, int tick) {
        for (const auto *curve : curves) {
            if (curve->localStart() <= tick && tick < curve->localEndTick())
                return curve->values().at((tick - curve->localStart()) / curve->step);
        }
        return -1;
    }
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
    QVERIFY(editor.view.isVisible() && editor.view.height() > 200);
    QVERIFY(editor.view.setViewportScale(1.0, 1.0));
    editor.view.setViewportStartTick(0);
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
    QCOMPARE(parameter->curves(Param::Edited).size(), 1);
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
    QVERIFY(parameter->curves(Param::Edited).isEmpty());
    QVERIFY(editor.foreground->editedCurves().isEmpty());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    QVERIFY(historyManager->isOnSavePoint());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);

    if (useTouch) {
        const auto beforeNavigation = runtime.documentVersion();
        const auto initialScroll = editor.view.horizontalBarValue();
        QSignalSpy panRequested(&editor.view, &ParamEditorCanvas::horizontalPanRequested);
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
        const auto panPixels = [&] {
            double pixels = 0;
            for (const auto &arguments : panRequested)
                pixels += arguments.first().toDouble();
            return pixels;
        };
        touch.press(0, press).commit();
        touchPressed = true;
        touch.move(0, press + QPoint(-30, 0)).commit();
        touch.move(0, panEnd).commit();
        QTRY_COMPARE(panPixels(), double(panEnd.x() - press.x()));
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
    QCOMPARE(parameter->curves(Param::Edited).size(), 1);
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

void ApplicationGuiTests::incompatibleParameterStrokeDiscardsTheWholePreview() {
    auto *clip = defaultSingingClip(*context->m_appModel);
    QVERIFY(clip);
    auto &runtime = *context->m_coreRuntime;
    const auto id = Automation::ClipId(clip->id());
    Automation::CurveDraftDto original;
    original.values = QList<int>(240, 800);
    Automation::CurveDraftDto prefix;
    prefix.values = QList<int>(136, 100);
    Automation::CurveDraftDto shifted;
    shifted.localStart = 723;
    shifted.values = QList<int>(80, 300);
    shifted.values[0] = 200;
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), id, ParamInfo::MouthOpening,
                                                  Param::Original, {original}));
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), id, ParamInfo::MouthOpening,
                                                  Param::Edited, {prefix, shifted}));
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    ParameterEditorFixture editor(clip);
    QVERIFY(editor.foreground);
    QVERIFY(editor.view.setViewportScale(1.0, 1.0));
    editor.view.setViewportStartTick(0);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto start = editor.pointFor(480, 500);
    const auto middle = editor.pointFor(600, 500);
    const auto finish = editor.pointFor(960, 500);
    for (const auto mode : {ParamEditorEditMode::Draw, ParamEditorEditMode::Trace}) {
        editor.view.setEditMode(mode);
        QSignalSpy discarded(editor.foreground, &ParamCurveModel::editDiscarded);
        QSignalSpy committed(editor.foreground, &ParamCurveModel::editCommitted);
        QTest::mousePress(&editor.window, Qt::LeftButton, Qt::NoModifier, start);
        editor.moveWithButton(middle);
        const auto previewValue = valueAt(editor.foreground->editedCurves(), 540);
        if (mode == ParamEditorEditMode::Trace)
            editor.moveWithButton(finish);
        QTest::mouseRelease(&editor.window, Qt::LeftButton, Qt::NoModifier, finish);
        QVERIFY(previewValue > 100);
        QVERIFY(!discarded.isEmpty());
        QVERIFY(committed.isEmpty());
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QVERIFY(!historyManager->canUndo());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        const auto &curves = editor.foreground->editedCurves();
        QCOMPARE(curves.size(), 2);
        QCOMPARE(curves.first()->values(), prefix.values);
        QCOMPARE(curves.last()->localStart(), shifted.localStart);
        QCOMPARE(curves.last()->values(), shifted.values);
    }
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
    QTRY_VERIFY(editor.view.isVisible() && editor.view.height() > 200);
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
    QTRY_VERIFY(editor.view.isVisible() && editor.view.height() > 200);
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
    QTRY_VERIFY(editor.window.isActive() && editor.view.height() > 200);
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
