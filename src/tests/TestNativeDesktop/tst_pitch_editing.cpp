#include "tst_native_desktop.h"
#include "PianoEditorFixture.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/PointerEvents.h"
#include "../TestSupport/PointerInput.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollUtils.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorCanvasItem.h"

#include <lite/History/ActionSequence.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>

#include <QApplication>
#include <QCursor>
#include <QEventLoop>
#include <QMap>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTouchEvent>
#include <QPointingDevice>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>
#include <optional>

using NativePiano::ExistingNoteFixture;
using NativePiano::sendStationaryHover;

void NativeDesktopTests::pitchAnchorInsertionAndCanceledDragUseTheRealEditor_data() {
    QTest::addColumn<bool>("crossCurve");
    QTest::newRow("within-curve") << false;
    QTest::newRow("across-curves") << true;
}

void NativeDesktopTests::anchorSelectionMovesTheGroupAtomically_data() {
    QTest::addColumn<bool>("acrossCurves");
    QTest::addColumn<bool>("edgeScroll");
    QTest::newRow("within-curve") << false << false;
    QTest::newRow("across-curves") << true << false;
    QTest::newRow("edge-scroll") << false << true;
}

void NativeDesktopTests::anchorSelectionMovesTheGroupAtomically() {
    QFETCH(bool, acrossCurves);
    QFETCH(bool, edgeScroll);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize(edgeScroll ? 38400 : 3840);
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    Automation::CurveDraftDto first;
    first.type = Automation::CurveDraftDto::Type::Anchor;
    first.nodes = {
        {480,                       6000,                       AnchorNode::Hermite},
        {960,                       6300,                       AnchorNode::Hermite},
        {edgeScroll ? 10000 : 1440, acrossCurves ? 6400 : 6000, AnchorNode::None   }
    };
    QList<Automation::CurveDraftDto> curves{first};
    if (acrossCurves) {
        auto second = first;
        second.nodes = {
            {1920, 6000, AnchorNode::Hermite},
            {2400, 6300, AnchorNode::Hermite},
            {2880, 6400, AnchorNode::None   }
        };
        curves.append(second);
    }
    QVERIFY(fixture.runtime().parameters().replaceParameter(
        fixture.command(), Automation::ClipId(fixture.clip->id()), ParamInfo::Pitch, Param::Edited,
        curves));
    auto *pitch = fixture.clip->params.getParamByName(ParamInfo::Pitch);
    QVERIFY(pitch);
    const auto anchors = [&] {
        QMap<int, QPair<int, int>> result;
        for (const auto *curve : pitch->curves(Param::Edited)) {
            const auto *anchorCurve = dynamic_cast<const AnchorCurve *>(curve);
            if (!anchorCurve)
                continue;
            for (const auto *node : anchorCurve->nodes())
                result.insert(node->id(), {node->pos(), node->value()});
        }
        return result;
    };
    const auto initial = anchors();
    QList<int> selected;
    for (auto it = initial.cbegin(); it != initial.cend(); ++it)
        if (it.value().first == 480 || it.value().first == (acrossCurves ? 1920 : 960))
            selected.append(it.key());
    QCOMPARE(selected.size(), 2);
    canvas.setEditMode(ClipEditorGlobal::EditPitchAnchor);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    historyManager->reset();
    const auto before = fixture.runtime().documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto selectGroup = [&] {
        if (edgeScroll) {
            QVERIFY(canvas.centerAt(1920, 60));
            fixture.waitForFrame();
            if (QTest::currentTestFailed())
                return;
        }
        const auto start = fixture.pointFor(360, acrossCurves ? 60.5 : 64);
        const auto end = fixture.pointFor(acrossCurves ? 2040 : 1200, acrossCurves ? 59.5 : 59);
        QVERIFY(canvas.boundingRect().toRect().contains(start) && canvas.boundingRect().toRect().contains(end));
        fixture.hoverAt(start);
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas.window(), end);
        fixture.waitForFrame(QEventLoop::ExcludeUserInputEvents);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeModel);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, end);
        QCoreApplication::processEvents();
        fixture.waitForFrame();
    };
    const auto press = fixture.pointFor(480, 60);
    auto release = fixture.pointFor(720, 61);
    if (edgeScroll)
        release.setX(canvas.width() - 2);
    const auto releasePointer = [&] {
        if (edgeScroll)
            QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
        else
            QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
    };
    const auto cancelPointer = qScopeGuard([&] {
        if (edgeScroll) {
            QEvent deactivate(QEvent::WindowDeactivate);
            QApplication::sendEvent(canvas.window(), &deactivate);
            releasePointer();
        }
    });
    const auto dragGroup = [&] {
        const auto startTick = canvas.startTick();
        fixture.hoverAt(press);
        if (edgeScroll) {
            QVERIFY(canvas.window());
            // The scroll timer checks Qt's application-wide mouse-button state.
            QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
            QCursor::setPos(canvas.mapToGlobal(release).toPoint());
            QTest::mouseMove(canvas.window(), release);
            QVERIFY(QGuiApplication::mouseButtons().testFlag(Qt::LeftButton));
            sendStationaryHover(canvas, press);
        } else {
            QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
            QTest::mouseMove(canvas.window(), release);
        }
        fixture.waitForFrame(QEventLoop::ExcludeUserInputEvents);
        if (edgeScroll) {
            QTRY_VERIFY(canvas.startTick() > startTick);
            const auto scrollingTick = canvas.startTick();
            QTRY_VERIFY(canvas.startTick() > scrollingTick);
        }
    };
    selectGroup();
    if (QTest::currentTestFailed())
        return;
    dragGroup();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(anchors(), initial);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeModel);
    QTest::keyClick(canvas.window(), Qt::Key_Escape);
    releasePointer();
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    if (edgeScroll) {
        const auto stoppedTick = canvas.startTick();
        QTest::qWait(80);
        QCOMPARE(canvas.startTick(), stoppedTick);
    }
    selectGroup();
    if (QTest::currentTestFailed())
        return;
    dragGroup();
    if (QTest::currentTestFailed())
        return;
    releasePointer();
    QCoreApplication::processEvents();
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!editSessionManager->hasActiveTransaction());
    const auto moved = anchors();
    QCOMPARE(moved.keys(), initial.keys());
    const auto tickPerPixel = (canvas.endTick() - canvas.startTick()) / canvas.width();
    const auto delta = moved.value(selected.first()).first - initial.value(selected.first()).first;
    if (edgeScroll)
        QVERIFY(delta > (release.x() - press.x()) * tickPerPixel);
    else
        QVERIFY(qAbs(delta - 240) <= tickPerPixel);
    for (auto it = initial.cbegin(); it != initial.cend(); ++it) {
        const auto actual = moved.value(it.key());
        if (selected.contains(it.key())) {
            QCOMPARE(actual.first - it.value().first, delta);
            QCOMPARE(actual.second - it.value().second, 100);
        } else {
            QCOMPARE(actual, it.value());
        }
    }
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    if (edgeScroll) {
        const auto stoppedTick = canvas.startTick();
        QTest::qWait(80);
        QCOMPARE(canvas.startTick(), stoppedTick);
    }
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(anchors(), initial);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(fixture.runtime().history().redo(fixture.command()));
    QCOMPARE(anchors(), moved);
    fixture.waitForFrame();
}

void NativeDesktopTests::pitchAnchorInsertionAndCanceledDragUseTheRealEditor() {
    QFETCH(bool, crossCurve);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    Automation::CurveDraftDto draft;
    draft.type = Automation::CurveDraftDto::Type::Anchor;
    draft.nodes = {
        {480,  6000, AnchorNode::Hermite},
        {1440, 6000, AnchorNode::None   }
    };
    QList<Automation::CurveDraftDto> curves{draft};
    if (crossCurve) {
        auto target = draft;
        target.nodes = {
            {1920, 6000, AnchorNode::Hermite},
            {2880, 6000, AnchorNode::None   }
        };
        curves.append(target);
    }
    QVERIFY(fixture.runtime().parameters().replaceParameter(
        fixture.command(), Automation::ClipId(fixture.clip->id()), ParamInfo::Pitch, Param::Edited,
        curves));
    auto *pitch = fixture.clip->params.getParamByName(ParamInfo::Pitch);
    QVERIFY(pitch);
    const auto anchorCurve = [&] {
        return dynamic_cast<const AnchorCurve *>(pitch->curves(Param::Edited).value(0));
    };
    QVERIFY(anchorCurve());
    canvas.setEditMode(ClipEditorGlobal::EditPitchAnchor);
    historyManager->reset();
    const auto before = fixture.runtime().documentVersion();
    const auto position = fixture.pointFor(960, 62);
    QVERIFY(canvas.boundingRect().toRect().contains(position));
    QTest::mouseDClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, position);
    QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, position);
    QVERIFY(anchorCurve());
    QCOMPARE(anchorCurve()->nodes().count(), 3);
    const auto *inserted = anchorCurve()->nodes().toList().at(1);
    const auto tickPerPixel = (canvas.endTick() - canvas.startTick()) / canvas.width();
    QVERIFY(qAbs(inserted->pos() - 960) <= tickPerPixel);
    QCOMPARE(inserted->value(), 6200);
    const auto insertedTick = inserted->pos();
    const auto insertedId = inserted->id();
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    const auto beforeAppend = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto appendPosition = fixture.pointFor(1680, 61);
    QTest::mouseMove(canvas.window(), appendPosition);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeAppend);
    QCOMPARE(anchorCurve()->nodes().toList().last()->interpMode(), AnchorNode::None);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, appendPosition);
    QCOMPARE(anchorCurve()->nodes().count(), 4);
    const auto appendedNodes = anchorCurve()->nodes().toList();
    QVERIFY(qAbs(appendedNodes.last()->pos() - 1680) <= tickPerPixel);
    QCOMPARE(appendedNodes.last()->value(), 6100);
    QCOMPARE(appendedNodes.last()->interpMode(), AnchorNode::None);
    QCOMPARE(appendedNodes.at(2)->interpMode(), AnchorNode::Hermite);
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeAppend);
    inserted = anchorCurve()->nodes().toList().at(1);
    const auto *historyEntry = historyManager->nextUndoEntry();
    const auto beforeCancel = fixture.runtime().documentVersion();
    const auto press = fixture.pointFor(insertedTick, 62);
    const auto targetTick = crossCurve ? 2400 : insertedTick + 240;
    const auto release = fixture.pointFor(targetTick, 61);
    QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
    QTest::mouseMove(canvas.window(), release);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(inserted->pos(), insertedTick);
    QCOMPARE(inserted->value(), 6200);
    QTest::keyClick(canvas.window(), Qt::Key_Escape);
    QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.runtime().documentVersion(), beforeCancel);
    QCOMPARE(historyManager->nextUndoEntry(), historyEntry);
    const auto *restored = anchorCurve()->nodes().toList().at(1);
    QCOMPARE(restored->id(), insertedId);
    QCOMPARE(restored->pos(), insertedTick);
    QCOMPARE(restored->value(), 6200);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    if (crossCurve) {
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(canvas.window(), release);
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeAppend);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(anchorCurve()->nodes().count(), 2);
        const auto *target =
            dynamic_cast<const AnchorCurve *>(pitch->curves(Param::Edited).value(1));
        QVERIFY(target);
        QCOMPARE(target->nodes().count(), 3);
        const auto *moved = target->nodes().toList().at(1);
        QCOMPARE(moved->id(), insertedId);
        QVERIFY(qAbs(moved->pos() - targetTick) <= tickPerPixel);
        QCOMPARE(moved->value(), 6100);
        QVERIFY(fixture.runtime().history().undo(fixture.command()));
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeAppend);

        QList<int> nodeIds;
        for (const auto *curve : pitch->curves(Param::Edited)) {
            const auto *anchors = dynamic_cast<const AnchorCurve *>(curve);
            QVERIFY(anchors);
            for (const auto *node : anchors->nodes())
                nodeIds.append(node->id());
        }
        const auto beforeMerge = fixture.runtime().documentVersion();
        QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, fixture.pointFor(1440, 60));
        const auto nextEndpoint = fixture.pointFor(1920, 60);
        QTest::mouseMove(canvas.window(), nextEndpoint);
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeAppend);
        QCOMPARE(fixture.runtime().documentVersion(), beforeMerge);
        QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, nextEndpoint);
        QCOMPARE(pitch->curves(Param::Edited).size(), 1);
        QVERIFY(anchorCurve());
        const auto mergedNodes = anchorCurve()->nodes().toList();
        QCOMPARE(mergedNodes.size(), nodeIds.size());
        const QList<int> ticks{480, insertedTick, 1440, 1920, 2880};
        const QList<int> values{6000, 6200, 6000, 6000, 6000};
        for (int index = 0; index < mergedNodes.size(); ++index) {
            QCOMPARE(mergedNodes[index]->id(), nodeIds[index]);
            QCOMPARE(mergedNodes[index]->pos(), ticks[index]);
            QCOMPARE(mergedNodes[index]->value(), values[index]);
        }
        QCOMPARE(fixture.runtime().documentVersion().revision, beforeMerge.revision + 1);
        QVERIFY(fixture.runtime().history().undo(fixture.command()));
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeAppend);
    }
    QVERIFY(fixture.runtime().history().undo(fixture.command()));
    QVERIFY(anchorCurve());
    QCOMPARE(anchorCurve()->nodes().count(), 2);
    QCOMPARE(anchorCurve()->nodes().toList().first()->pos(), 480);
    QCOMPARE(anchorCurve()->nodes().toList().last()->pos(), 1440);
    QVERIFY(!historyManager->canUndo());
    fixture.waitForFrame();
}

void NativeDesktopTests::pitchStrokePreviewsCancelAndCommit_data() {
    QTest::addColumn<EditorViewGlobal::PianoRollEditMode>("mode");
    QTest::addColumn<bool>("penEraser");
    QTest::addColumn<bool>("finger");
    QTest::newRow("draw") << EditorViewGlobal::DrawPitch << false << false;
    QTest::newRow("trace-original") << EditorViewGlobal::TracePitch << false << false;
    QTest::newRow("erase") << EditorViewGlobal::ErasePitch << false << false;
    QTest::newRow("pen-eraser-under-draw-tool") << EditorViewGlobal::DrawPitch << true << false;
    QTest::newRow("finger-draw-and-system-cancel") << EditorViewGlobal::DrawPitch << false << true;
}

void NativeDesktopTests::pitchStrokePreviewsCancelAndCommit() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    QFETCH(EditorViewGlobal::PianoRollEditMode, mode);
    QFETCH(bool, penEraser);
    QFETCH(bool, finger);
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    Automation::CurveDraftDto original;
    original.values = QList<int>(385, 6000);
    auto edited = original;
    edited.values.fill(6100);
    const auto clipId = Automation::ClipId(fixture.clip->id());
    QVERIFY(fixture.runtime().parameters().replaceParameter(
        fixture.command(), clipId, ParamInfo::Pitch, Param::Original, {original}));
    QVERIFY(fixture.runtime().parameters().replaceParameter(
        fixture.command(), clipId, ParamInfo::Pitch, Param::Edited, {edited}));
    auto *pitch = fixture.clip->params.getParamByName(ParamInfo::Pitch);
    QVERIFY(pitch);
    const auto *originalCurve =
        dynamic_cast<const DrawCurve *>(pitch->curves(Param::Original).first());
    const auto *editedCurve = dynamic_cast<const DrawCurve *>(pitch->curves(Param::Edited).first());
    QVERIFY(originalCurve && editedCurve);
    const DrawCurve originalBefore(*originalCurve);
    const DrawCurve editedBefore(*editedCurve);
    canvas.setEditMode(mode);
    historyManager->reset();
    const auto before = fixture.runtime().documentVersion();
    const auto start = fixture.pointFor(480, 61);
    const auto finish = fixture.pointFor(960, 63);
    QVERIFY(canvas.boundingRect().toRect().contains(start) && canvas.boundingRect().toRect().contains(finish));
    const auto unchanged = [&] {
        QCOMPARE(pitch->curves(Param::Edited).size(), 1);
        const auto *curve = dynamic_cast<const DrawCurve *>(pitch->curves(Param::Edited).first());
        QVERIFY(curve);
        QCOMPARE(*curve, editedBefore);
    };
    const QPointingDevice pen(
        QStringLiteral("Fixture pitch eraser"), 1003, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Eraser,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    auto *touchDevice = QTest::createTouchDevice();
    auto touchSequence = QTest::touchEvent(canvas.window(), touchDevice, false);
    const auto fingerEditing = appOptions->general()->drawParamWithFinger;
    if (finger)
        appOptions->general()->drawParamWithFinger = true;
    const auto cancelPointer = qScopeGuard([&] {
        if (finger) {
            QTouchEvent cancel(QEvent::TouchCancel, touchDevice);
            QApplication::sendEvent(canvas.window(), &cancel);
        }
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(canvas.window(), &deactivate);
        appOptions->general()->drawParamWithFinger = fingerEditing;
    });
    const auto press = [&] {
        if (finger)
            touchSequence.press(0, start).commit();
        else if (penEraser)
            QVERIFY(TestSupport::sendTabletEvent(*canvas.window(), pen, QEvent::TabletPress, start, 0.7,
                                                 Qt::LeftButton, Qt::LeftButton));
        else
            QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, start);
    };
    const auto move = [&] {
        if (finger)
            touchSequence.move(0, finish).commit();
        else if (penEraser)
            QVERIFY(TestSupport::sendTabletEvent(*canvas.window(), pen, QEvent::TabletMove, finish, 0.7,
                                                 Qt::NoButton, Qt::LeftButton));
        else
            QTest::mouseMove(canvas.window(), finish);
    };
    const auto release = [&] {
        if (finger)
            touchSequence.release(0, finish).commit();
        else if (penEraser)
            QVERIFY(TestSupport::sendTabletEvent(*canvas.window(), pen, QEvent::TabletRelease, finish, 0,
                                                 Qt::LeftButton, Qt::NoButton));
        else
            QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, finish);
    };
    press();
    move();
    QTRY_VERIFY(editSessionManager->hasActiveTransaction());
    unchanged();
    QCOMPARE(fixture.runtime().documentVersion(), before);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    if (finger) {
        QTouchEvent cancel(QEvent::TouchCancel, touchDevice);
        cancel.setAccepted(false);
        QApplication::sendEvent(canvas.window(), &cancel);
    } else {
        QTest::keyClick(canvas.window(), Qt::Key_Escape);
    }
    release();
    QVERIFY(!editSessionManager->hasActiveTransaction());
    unchanged();
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    press();
    move();
    release();
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(fixture.runtime().documentVersion().revision, before.revision + 1);
    const auto sampleAt = [&](int tick) -> std::optional<int> {
        for (const auto *curve : pitch->curves(Param::Edited)) {
            const auto *draw = dynamic_cast<const DrawCurve *>(curve);
            if (draw && tick >= draw->localStart() && tick < draw->localEndTick())
                return draw->values().at((tick - draw->localStart()) / draw->step);
        }
        return std::nullopt;
    };
    const auto checkDrawnSample = [&] {
        QVERIFY(sampleAt(720));
        // Integer mouse positions limit precision to one pixel of the pitch scale.
        const auto centsPerPixel = 100.0 / (ClipEditorGlobal::noteHeight * canvas.scaleY());
        QVERIFY(qAbs(*sampleAt(720) - 6200) <= centsPerPixel);
    };
    QCOMPARE(sampleAt(200), std::optional<int>(6100));
    QCOMPARE(sampleAt(1500), std::optional<int>(6100));
    if (mode == EditorViewGlobal::ErasePitch || penEraser) {
        QVERIFY(!sampleAt(720));
    } else if (mode == EditorViewGlobal::TracePitch) {
        QCOMPARE(sampleAt(720), std::optional<int>(6000));
    } else {
        checkDrawnSample();
    }
    const auto *currentOriginal =
        dynamic_cast<const DrawCurve *>(pitch->curves(Param::Original).first());
    QVERIFY(currentOriginal);
    QCOMPARE(*currentOriginal, originalBefore);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    historyManager->undo();
    unchanged();
    QVERIFY(!historyManager->canUndo());
    if (mode == EditorViewGlobal::ErasePitch) {
        canvas.setEditMode(EditorViewGlobal::DrawPitch);
        QTest::mousePress(canvas.window(), Qt::RightButton, {}, start);
        QTest::mouseMove(canvas.window(), finish);
        QTest::mouseRelease(canvas.window(), Qt::RightButton, {}, finish);
        QVERIFY(!sampleAt(720));
        QCOMPARE(sampleAt(200), std::optional<int>(6100));
        QCOMPARE(sampleAt(1500), std::optional<int>(6100));
        QVERIFY(historyManager->canUndo());
        historyManager->undo();
        unchanged();
    }
    if (penEraser) {
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas.window(), finish);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, finish);
        checkDrawnSample();
        historyManager->undo();
        unchanged();
        QVERIFY(!historyManager->canUndo());
    }
    fixture.waitForFrame();
}

void NativeDesktopTests::incompatiblePitchStrokeDiscardsTheWholePreview() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = fixture.runtime();
    const auto clipId = Automation::ClipId(fixture.clip->id());
    Automation::CurveDraftDto original;
    original.values = QList<int>(240, 6000);
    Automation::CurveDraftDto prefix;
    prefix.values = QList<int>(136, 6100);
    Automation::CurveDraftDto shifted;
    shifted.localStart = 723;
    shifted.values = QList<int>(80, 6400);
    shifted.values[0] = 6200;
    QVERIFY(runtime.parameters().replaceParameter(fixture.command(), clipId, ParamInfo::Pitch,
                                                  Param::Original, {original}));
    QVERIFY(runtime.parameters().replaceParameter(fixture.command(), clipId, ParamInfo::Pitch,
                                                  Param::Edited, {prefix, shifted}));
    auto &canvas = *fixture.canvas;
    const auto start = fixture.pointFor(480, 62);
    const auto middle = fixture.pointFor(600, 62);
    const auto finish = fixture.pointFor(960, 63);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    for (const auto mode : {EditorViewGlobal::DrawPitch, EditorViewGlobal::TracePitch,
                            EditorViewGlobal::ErasePitch}) {
        canvas.setEditMode(mode);
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas.window(), middle);
        const bool editing = editSessionManager->hasActiveTransaction();
        if (mode != EditorViewGlobal::DrawPitch)
            QTest::mouseMove(canvas.window(), finish);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, finish);
        QVERIFY(editing);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QVERIFY(!historyManager->canUndo());
        QCOMPARE(runtime.documentVersion(), before);
        const auto snapshot = runtime.parameters().getParameter(before.documentId, clipId,
                                                                ParamInfo::Pitch, Param::Edited);
        QVERIFY(snapshot);
        const auto &curves = snapshot.get().curves;
        QCOMPARE(curves.size(), 2);
        QCOMPARE(curves.first().values, prefix.values);
        QCOMPARE(curves.last().localStart, shifted.localStart);
        QCOMPARE(curves.last().values, shifted.values);
    }
}

void NativeDesktopTests::pitchModulationUsesTheInferredBaseline() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    fixture.configureInference();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = fixture.runtime();
    const auto clipId = Automation::ClipId(fixture.clip->id());
    const auto settled = [&] { return fixture.inferenceSettled(); };
    QTRY_VERIFY_WITH_TIMEOUT(settled(), 15000);
    auto *pitch = fixture.clip->params.getParamByName(ParamInfo::Pitch);
    QVERIFY(pitch && !pitch->curves(Param::Original).isEmpty());
    Automation::CurveDraftDto edited;
    edited.values = QList<int>(385, 6200);
    QVERIFY(runtime.parameters().replaceParameter(fixture.command(), clipId, ParamInfo::Pitch,
                                                  Param::Edited, {edited}));
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(settled(), 15000);
    auto &canvas = *fixture.canvas;
    canvas.setEditMode(ClipEditorGlobal::ModulatePitch);
    historyManager->reset();
    auto before = runtime.documentVersion();
    const auto snapshot = [&] {
        QList<DrawCurve> result;
        for (const auto *curve : pitch->curves(Param::Edited))
            result.append(*static_cast<const DrawCurve *>(curve));
        return result;
    };
    const auto initial = snapshot();
    const auto start = fixture.pointFor(600, 60);
    const auto end = fixture.pointFor(840, 60);
    const auto press = fixture.pointFor(720, 60);
    const auto release = press + QPoint(0, 100);
    for (const auto &point : {start, end, press, release})
        QVERIFY(canvas.boundingRect().toRect().contains(point));
    const auto selectRange = [&] {
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas.window(), end);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, end);
        for (const auto &boundary :
             {qMakePair(fixture.pointFor(545, 60), start),
              qMakePair(start, fixture.pointFor(545, 60)),
              qMakePair(fixture.pointFor(895, 60), end), qMakePair(end, fixture.pointFor(895, 60)),
              qMakePair(start, fixture.pointFor(520, 60)),
              qMakePair(end, fixture.pointFor(920, 60))}) {
            QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, boundary.first);
            QTest::mouseMove(canvas.window(), boundary.second);
            QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, boundary.second);
        }
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(snapshot(), initial);
    };
    selectRange();
    if (QTest::currentTestFailed())
        return;
    const auto outside = fixture.pointFor(1600, 60);
    QVERIFY(canvas.boundingRect().toRect().contains(outside));
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, outside);
    QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(snapshot(), initial);
    QCOMPARE(runtime.documentVersion(), before);
    const auto originalName = fixture.clip->name();
    const auto *targetNote = fixture.clip->findNoteById(fixture.noteId);
    QVERIFY(targetNote);
    const auto originalStart = targetNote->localStart();
    const auto timeline = runtime.timeline().getTimeline(runtime.documentVersion().documentId);
    QVERIFY(timeline && !timeline.get().tempos.isEmpty());
    const auto originalTempos = timeline.get().tempos;
    for (const auto change : {QByteArrayLiteral("clip-name"), QByteArrayLiteral("note-position"),
                              QByteArrayLiteral("tempo")}) {
        selectRange();
        if (QTest::currentTestFailed())
            return;
        if (change == QByteArrayLiteral("note-position")) {
            QVERIFY(runtime.notes().moveNotes(fixture.command(), clipId,
                                              {Automation::NoteId(fixture.noteId)}, 120, 0));
            QCOMPARE(targetNote->localStart(), originalStart + 120);
        } else if (change == QByteArrayLiteral("clip-name")) {
            QVERIFY(runtime.project().renameClip(fixture.command(), clipId,
                                                 QStringLiteral("Renamed while selecting pitch")));
            QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        } else {
            const auto tempo = originalTempos.first().value + 30.0;
            QVERIFY(runtime.timeline().setTempo(fixture.command(), 0, tempo));
            const auto changedTimeline =
                runtime.timeline().getTimeline(runtime.documentVersion().documentId);
            QVERIFY(changedTimeline);
            QCOMPARE(changedTimeline.get().tempos.first().value, tempo);
        }
        QTRY_VERIFY_WITH_TIMEOUT(settled(), 15000);
        const auto changed = runtime.documentVersion();
        QVERIFY(changed.revision > before.revision);
        QCOMPARE(snapshot(), initial);
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
        QCOMPARE(runtime.documentVersion(), changed);
        QCOMPARE(snapshot(), initial);
        QVERIFY(runtime.history().undo(fixture.command()));
        QTRY_VERIFY_WITH_TIMEOUT(settled(), 15000);
        QCOMPARE(fixture.clip->name(), originalName);
        QCOMPARE(targetNote->localStart(), originalStart);
        const auto restoredTimeline =
            runtime.timeline().getTimeline(runtime.documentVersion().documentId);
        QVERIFY(restoredTimeline);
        QCOMPARE(restoredTimeline.get().tempos, originalTempos);
        QCOMPARE(snapshot(), initial);
        before = runtime.documentVersion();
        QVERIFY(!historyManager->canUndo());
    }
    for (const bool rightButton : {false, true}) {
        selectRange();
        if (QTest::currentTestFailed())
            return;
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(canvas.window(), release);
        QVERIFY(editSessionManager->hasActiveTransaction());
        QCOMPARE(snapshot(), initial);
        QCOMPARE(runtime.documentVersion(), before);
        if (rightButton)
            QTest::mouseClick(canvas.window(), Qt::RightButton, Qt::NoModifier, release);
        else
            QTest::keyClick(canvas.window(), Qt::Key_Escape);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(snapshot(), initial);
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
    }

    selectRange();
    if (QTest::currentTestFailed())
        return;
    const auto factorHandle = QPoint(press.x(), 20);
    const auto factorRelease = factorHandle + QPoint(0, 100);
    QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, factorHandle);
    QTest::mouseMove(canvas.window(), factorRelease);
    QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, factorRelease);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QTRY_VERIFY_WITH_TIMEOUT(settled(), 15000);
    // Committing pitch also invalidates persisted variance results.
    QVERIFY(runtime.documentVersion().revision > before.revision);
    const auto sampleAt = [&](int tick) -> std::optional<int> {
        for (const auto *curve : pitch->curves(Param::Edited)) {
            const auto *draw = dynamic_cast<const DrawCurve *>(curve);
            if (draw && tick >= draw->localStart() && tick < draw->localEndTick())
                return draw->values().at((tick - draw->localStart()) / draw->step);
        }
        return std::nullopt;
    };
    QCOMPARE(sampleAt(720), std::optional<int>(6000));
    for (int tick : {560, 880})
        QCOMPARE(sampleAt(tick), std::optional<int>(6000));
    for (int tick : {500, 940}) {
        const auto transition = sampleAt(tick);
        QVERIFY2(
            transition && *transition > 6000 && *transition < 6200,
            qPrintable(
                QStringLiteral("Transition at %1: %2").arg(tick).arg(transition.value_or(-1))));
    }
    QCOMPARE(sampleAt(200), std::optional<int>(6200));
    QCOMPARE(sampleAt(1500), std::optional<int>(6200));
    historyManager->undo();
    QCOMPARE(snapshot(), initial);
    QVERIFY(!historyManager->canUndo());
    QTRY_VERIFY_WITH_TIMEOUT(settled(), 15000);
    QCOMPARE(snapshot(), initial);
    QVERIFY2(fixture.backendError.isEmpty(), qPrintable(fixture.backendError));
}
