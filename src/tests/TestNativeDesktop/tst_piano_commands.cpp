#include "tst_native_desktop.h"
#include "Interface/EditorInteraction.h"
#include "PianoEditorFixture.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/PointerEvents.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/EditorContextMenus.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollUtils.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorCanvasItem.h"

#include <lite/GUI/Controls/ToolTip.h>

#include <lite/History/ActionSequence.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QMouseEvent>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTextDocument>
#include <QTouchEvent>
#include <QtTest/QTest>
#include <QQuickWindow>

#include <algorithm>
#include <cmath>

using NativePiano::ExistingNoteFixture;
using NativePiano::windowInputState;

void NativeDesktopTests::pianoMenuPasteAndVisibilityUseTheFullEditor() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.attachToApplication(), qPrintable(fixture.error));
    auto &runtime = *fixture.context->m_coreRuntime;
    const auto command = [&] {
        return Automation::CommandContext{.expected = runtime.documentVersion(),
                                          .source = Automation::InvocationSource::Test};
    };
    Automation::NoteDraftDto note;
    note.localStart = 480;
    note.length = 480;
    note.keyIndex = 60;
    note.lyric = QStringLiteral("la");
    note.language = QStringLiteral("eng");
    note.pronunciation.edited = QStringLiteral("lah");
    Automation::ClipDraftDto draft;
    draft.properties.length = 3840;
    draft.properties.clipLen = 3840;
    draft.notes = {note};
    Automation::TrackDraftDto track;
    track.clips = {draft};
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {track};
    QVERIFY(runtime.documents().commitNewDocument(command(), document));
    auto *clip = dynamic_cast<SingingClip *>(
        *fixture.context->m_appModel->tracks().first()->clips().begin());
    QVERIFY(clip);
    const auto sourceId = (*clip->notes().begin())->id();
    clipController->setClip(clip);
    appStatus->activeClipId = clip->id();
    TestSupport::PianoRollWindow surface;
    auto &editor = surface.view();
    auto *canvas = editor.canvas();
    QVERIFY(canvas);
    editor.setDataContext(clip);
    const auto clearContext = qScopeGuard([&] {
        editor.setDataContext(nullptr);
        clipController->setClip(nullptr);
    });
    const auto previousCursor = QCursor::pos();
    const auto restore = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    QSignalSpy frames(canvas, &EditorCanvasItem::frameSubmitted);
    QSignalSpy failed(canvas, &EditorCanvasItem::backendFailed);
    surface.resize(1000, 550);
    surface.show();
    auto *editorWindow = &surface;
    QVERIFY(editorWindow && QTest::qWaitForWindowExposed(editorWindow));
    surface.requestActivate();
    QVERIFY(QTest::qWaitForWindowFocused(editorWindow));
    QTRY_VERIFY(!frames.isEmpty());
    QVERIFY(editor.setViewScale(1, 1));
    QVERIFY(editor.centerAt(1920, 60));
    QVERIFY(editor.focusEditor());
    QVERIFY(failed.isEmpty());
    const auto point = [&](int tick, int key) {
        return QPoint(qRound((tick - canvas->startTick()) * canvas->width() /
                             (canvas->endTick() - canvas->startTick())),
                      qRound(canvas->height() / 2.0 + (canvas->centerKeyIndex() - key) *
                                                          ClipEditorGlobal::noteHeight *
                                                          canvas->scaleY()));
    };
    const auto before = runtime.documentVersion();
    historyManager->reset();
    const auto runMenu = [&](QPoint position, const QString &text, bool paste, bool commit,
                             bool mixedInterpolation = false) {
        const auto global = canvas->mapToGlobal(position).toPoint();
        TestSupport::hoverWindowAtGlobal(*editorWindow, global);
        QContextMenuEvent event(QContextMenuEvent::Mouse, canvas->mapToScene(position).toPoint(), global);
        QApplication::sendEvent(editorWindow, &event);
        const auto close = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        QCOMPARE(TestSupport::editorContextOwner(*menu), editorWindow);
        auto *action = TestSupport::editorContextAction(*menu, text);
        QVERIFY(action && action->isEnabled());
        if (mixedInterpolation) {
            for (const auto &label : {PianoRollContextMenuController::tr("Linear"),
                                      PianoRollContextMenuController::tr("Hermite")}) {
                auto *entry = TestSupport::editorContextAction(*menu, label);
                QVERIFY(entry && entry->isEnabled());
                QVERIFY(!entry->property("checked").toBool());
            }
        }
        if (paste) {
            const auto frame = frames.size();
            TestSupport::hoverPopupControl(action);
            QTRY_VERIFY(action->property("highlighted").toBool());
            QTRY_VERIFY(frames.size() > frame);
            QCOMPARE(clip->notes().count(), 1);
            QCOMPARE(runtime.documentVersion(), before);
            QVERIFY(!historyManager->canUndo());
        }
        if (commit)
            TestSupport::clickEditorContextAction(action);
        else
            TestSupport::dismissEditorContextMenu();
        QTRY_VERIFY(!TestSupport::editorContextMenu());
    };
    runMenu(point(720, 60), EditorInteraction::commandText(EditorInteraction::Command::Copy),
            false, true);
    if (QTest::currentTestFailed())
        return;
    for (bool commit : {false, true}) {
        runMenu(point(1920, 64), PianoRollContextMenuController::tr("&Paste"), true, commit);
        if (QTest::currentTestFailed())
            return;
        QTRY_COMPARE(clip->notes().count(), commit ? 2 : 1);
    }
    Note *pasted = nullptr;
    for (auto *candidate : clip->notes()) {
        if (candidate->id() != sourceId)
            pasted = candidate;
    }
    QVERIFY(pasted);
    QCOMPARE(pasted->localStart(), 1920);
    QCOMPARE(pasted->keyIndex(), note.keyIndex);
    QCOMPARE(pasted->pronunciation().edited, note.pronunciation.edited);
    const auto pastedId = pasted->id();
    const auto *entry = historyManager->nextUndoEntry();
    QVERIFY(entry && entry->focusTransition());
    QVERIFY(editor.setPitchViewport(84, 1));
    QCOMPARE(editor.focusVisibility(entry->focusTransition()->after),
             HistoryFocusVisibility::ScrollRequired);
    QVERIFY(editor.revealFocus(entry->focusTransition()->after, false));
    QCOMPARE(editor.focusVisibility(entry->focusTransition()->after),
             HistoryFocusVisibility::Visible);
    QVERIFY(!appStatus->pianoRollVisibleRect.get().isEmpty());
    surface.hide();
    QVERIFY(appStatus->pianoRollVisibleRect.get().isEmpty());
    QTRY_VERIFY(!editorWindow->isExposed());
    surface.show();
    QVERIFY(QTest::qWaitForWindowExposed(editorWindow));
    surface.raise();
    surface.requestActivate();
    QVERIFY(QTest::qWaitForWindowFocused(editorWindow));
    QTRY_VERIFY(!appStatus->pianoRollVisibleRect.get().isEmpty());
    historyManager->undo();
    QCOMPARE(clip->notes().count(), 1);
    QVERIFY(!clip->findNoteById(pastedId));
    QVERIFY(clip->findNoteById(sourceId));
    QVERIFY(!historyManager->canUndo());
    QVERIFY(failed.isEmpty());

    QVERIFY(editor.centerAt(1920, 60));
    Automation::CurveDraftDto anchors;
    anchors.type = Automation::CurveDraftDto::Type::Anchor;
    anchors.nodes = {
        {480,  6000, AnchorNode::Hermite},
        {960,  6100, AnchorNode::Hermite},
        {1440, 6000, AnchorNode::None   }
    };
    QVERIFY(runtime.parameters().replaceParameter(command(), Automation::ClipId(clip->id()),
                                                  ParamInfo::Pitch, Param::Edited, {anchors}));
    auto *pitch = clip->params.getParamByName(ParamInfo::Pitch);
    QVERIFY(pitch);
    const auto anchorNodes = [&] {
        return dynamic_cast<const AnchorCurve *>(pitch->curves(Param::Edited).first())
            ->nodes()
            .toList();
    };
    const auto beforeAnchorMenu = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    editor.onEditModeChanged(ClipEditorGlobal::EditPitchAnchor);
    runMenu(point(960, 61), PianoRollContextMenuController::tr("Linear"), false, true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(anchorNodes().size(), 3);
    QCOMPARE(anchorNodes().at(0)->interpMode(), AnchorNode::Hermite);
    QCOMPARE(anchorNodes().at(1)->interpMode(), AnchorNode::Linear);
    QCOMPARE(anchorNodes().at(2)->interpMode(), AnchorNode::None);
    const auto beforeMixedMenu = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    const auto mixedVersion = runtime.documentVersion();
    const auto *linearEntry = historyManager->nextUndoEntry();
    QTest::keyClick(canvas->window(), Qt::Key_Escape);
    const auto selectStart = point(360, 64);
    const auto selectEnd = point(1200, 59);
    TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::NoModifier, selectStart);
    TestSupport::trackMouseMove(canvas, selectEnd);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, selectEnd);
    QCOMPARE(runtime.documentVersion(), mixedVersion);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), beforeMixedMenu);
    runMenu(point(960, 61), PianoRollContextMenuController::tr("Hermite"), false, true, true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(anchorNodes().at(0)->interpMode(), AnchorNode::Hermite);
    QCOMPARE(anchorNodes().at(1)->interpMode(), AnchorNode::Hermite);
    QCOMPARE(anchorNodes().at(2)->interpMode(), AnchorNode::None);
    QCOMPARE(runtime.documentVersion().revision, mixedVersion.revision + 1);
    QVERIFY(runtime.history().undo(command()));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), beforeMixedMenu);
    QCOMPARE(historyManager->nextUndoEntry(), linearEntry);
    runMenu(point(960, 61),
            EditorInteraction::commandText(EditorInteraction::Command::DeleteSelection), false,
            true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(anchorNodes().size(), 2);
    QCOMPARE(anchorNodes().first()->pos(), 480);
    QCOMPARE(anchorNodes().last()->pos(), 1440);
    QVERIFY(runtime.history().undo(command()));
    QCOMPARE(anchorNodes().size(), 3);
    QCOMPARE(anchorNodes().at(1)->interpMode(), AnchorNode::Linear);
    QVERIFY(runtime.history().undo(command()));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), beforeAnchorMenu);
    QVERIFY(runtime.history().undo(command()));
    QVERIFY(pitch->curves(Param::Edited).isEmpty());
    QVERIFY(!historyManager->canUndo());

    editor.onEditModeChanged(ClipEditorGlobal::DrawNote);
    const auto beforeError = runtime.documentVersion();
    const auto sourceNote = clip->findNoteById(sourceId)->serialize();
    const auto viewport = editor.viewState();
    const auto onePixelTicks = (canvas->endTick() - canvas->startTick()) / canvas->width();
    QSignalSpy failures(canvas, &EditorCanvasItem::backendFailed);
    const auto reason = QStringLiteral("graphics context unavailable");
    QTest::ignoreMessage(QtCriticalMsg, "[PianoRollCanvasItem] graphics context unavailable");
    editorWindow->sceneGraphError(QQuickWindow::ContextNotAvailable, reason);
    editorWindow->sceneGraphError(QQuickWindow::ContextNotAvailable, reason);
    QCOMPARE(failures.size(), 0);
    QTRY_COMPARE(failures.size(), 1);
    QCOMPARE(failures.first().first().toString(), reason);
    QCOMPARE(editor.canvas(), canvas);
    QTRY_COMPARE(editor.viewState().horizontalScale, viewport.horizontalScale);
    QCOMPARE(editor.viewState().verticalScale, viewport.verticalScale);
    QCOMPARE(editor.viewState().editMode, viewport.editMode);
    QTRY_VERIFY(std::abs(editor.viewState().centerTick - viewport.centerTick) <= onePixelTicks);
    QVERIFY(std::abs(editor.viewState().centerKeyIndex - viewport.centerKeyIndex) <=
            1.0 / (ClipEditorGlobal::noteHeight * viewport.verticalScale));
    QCOMPARE(runtime.documentVersion(), beforeError);
    surface.requestActivate();
    QVERIFY(QTest::qWaitForWindowFocused(editorWindow));
    QTRY_VERIFY2(editor.focusEditor(), qPrintable(windowInputState(surface, *canvas)));
    QVERIFY(editor.hasEditorFocus());
    const auto press = point(1440, 64);
    const auto release = point(1680, 64);
    QVERIFY(canvas->boundingRect().toRect().contains(press));
    QVERIFY(canvas->boundingRect().toRect().contains(release));
    for (const bool cancel : {true, false}) {
        TestSupport::trackMousePress(canvas, Qt::LeftButton, Qt::NoModifier, press);
        QMouseEvent drag(QEvent::MouseMove, canvas->mapToScene(release),
                         QPointF(canvas->mapToGlobal(release)), Qt::NoButton,
                         Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(editorWindow, &drag);
        QVERIFY(editSessionManager->hasActiveTransaction());
        if (cancel) {
            QTest::keyClick(editorWindow, Qt::Key_Escape);
            QVERIFY(!editSessionManager->hasActiveTransaction());
            QCOMPARE(runtime.documentVersion(), beforeError);
        }
        TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, release);
        QCOMPARE(clip->notes().count(), cancel ? 1 : 2);
    }
    for (const auto *created : clip->notes()) {
        if (created->id() == sourceId)
            QCOMPARE(created->serialize(), sourceNote);
        else {
            QCOMPARE(created->localStart(), 1440);
            QCOMPARE(created->length(), 240);
            QCOMPARE(created->keyIndex(), 64);
        }
    }
    historyManager->undo();
    QCOMPARE(clip->notes().count(), 1);
    QCOMPARE(clip->findNoteById(sourceId)->serialize(), sourceNote);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::inferenceErrorBadgesExplainOverlapsAndFollowUndo() {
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
    QList<Automation::NoteDraftDto> additional;
    for (const auto tick : {960, 1440}) {
        Automation::NoteDraftDto note;
        note.localStart = tick;
        note.length = 480;
        note.keyIndex = 60;
        note.lyric = TestSupport::fixtureLyric();
        note.language = TestSupport::fixtureLanguage();
        additional.append(note);
    }
    QVERIFY(runtime.notes().insertNotes(fixture.command(), clipId, additional));
    QTRY_VERIFY_WITH_TIMEOUT(fixture.inferenceSettled(), 15000);
    QCOMPARE(fixture.clip->notes().count(), 3);
    QVERIFY(fixture.clip->noteInferenceErrors().isEmpty());
    const auto notes = fixture.clip->notes().toList();
    const auto *first = notes.at(0);
    const auto *second = notes.at(1);
    const auto *third = notes.at(2);
    historyManager->reset();
    const auto cleanProject = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto initialVersion = runtime.documentVersion();
    QVERIFY(runtime.notes().moveNotes(fixture.command(), clipId, {Automation::NoteId(second->id())},
                                      -240, 0));
    QCOMPARE(runtime.documentVersion().revision, initialVersion.revision + 1);
    const auto *editEntry = historyManager->nextUndoEntry();
    QVERIFY(editEntry);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.clip->noteInferenceErrors().contains(first->id()) &&
                                 fixture.clip->noteInferenceErrors().contains(second->id()) &&
                                 fixture.inferenceSettled(),
                             15000);
    QCOMPARE(fixture.clip->noteInferenceErrors().value(first->id()).reason,
             NoteInferenceIssueReason::Overlapped);
    QVERIFY(!fixture.clip->noteInferenceErrors().contains(third->id()));
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    const auto badgeCenter = [&](const Note *note) {
        const auto topLeft = fixture.pointFor(note->localStart(), note->keyIndex() + 0.5);
        const auto topRight =
            fixture.pointFor(note->localStart() + note->length(), note->keyIndex() + 0.5);
        const QRectF rect(topLeft, QSizeF(topRight.x() - topLeft.x(),
                                          ClipEditorGlobal::noteHeight * canvas.scaleY()));
        return PianoRollUtils::noteErrorBadgeRect(rect).center().toPoint();
    };
    const auto errorToolTip = [&]() -> ToolTip * {
        for (auto *tip : canvas.findChildren<ToolTip *>()) {
            QTextDocument text;
            text.setHtml(tip->title());
            if (tip->isVisible() && text.toPlainText() == QStringLiteral("Overlapping note"))
                return tip;
        }
        return nullptr;
    };
    const auto overlappingVersion = runtime.documentVersion();
    const auto overlappingProject = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto selected = appStatus->selectedNotes.get();
    fixture.hoverAt(fixture.pointFor(1800, 66));
    fixture.hoverAt(badgeCenter(first));
    QTRY_VERIFY2(errorToolTip(), qPrintable(recentInput.join('\n')));
    // A fading tooltip stays visible until its animation finishes.
    errorToolTip()->setAnimationEnabled(false);
    QTextDocument message;
    message.setHtml(errorToolTip()->message().join('\n'));
    QCOMPARE(message.toPlainText(),
             QStringLiteral("This note overlaps another note and is ignored"));
    fixture.hoverAt(fixture.pointFor(1800, 66));
    QTRY_VERIFY(!errorToolTip());
    const auto secondBadge = badgeCenter(second);
    fixture.hoverAt(secondBadge);
    QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, secondBadge);
    QVERIFY(errorToolTip());
    const auto release = secondBadge + QPoint(1, 0);
    QTest::mouseMove(canvas.window(), release);
    QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY2(errorToolTip(), qPrintable(recentInput.join('\n')));
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->selectedNotes.get(), selected);
    QCOMPARE(runtime.documentVersion(), overlappingVersion);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), overlappingProject);
    QCOMPARE(historyManager->nextUndoEntry(), editEntry);
    QVERIFY(runtime.history().undo(fixture.command()));
    QTRY_VERIFY_WITH_TIMEOUT(
        fixture.clip->noteInferenceErrors().isEmpty() && fixture.inferenceSettled(), 15000);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!errorToolTip());
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), cleanProject);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(fixture.command()));
    QTRY_VERIFY_WITH_TIMEOUT(fixture.clip->noteInferenceErrors().contains(first->id()) &&
                                 fixture.inferenceSettled(),
                             15000);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), overlappingProject);
    fixture.hoverAt(fixture.pointFor(1800, 66));
    fixture.hoverAt(badgeCenter(first));
    QTRY_VERIFY2(errorToolTip(),
                 qPrintable(windowInputState(*canvas.window(), canvas) + '\n' + recentInput.join('\n')));
}
