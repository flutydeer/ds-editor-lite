#include "tst_native_desktop.h"
#include "PianoEditorFixture.h"
#include "../TestSupport/QuickPianoCoordinates.h"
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
#include "UI/Views/ClipEditor/PianoRoll/PianoRollUtils.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/Common/EditorItemGeometry.h"

#include <lite/GUI/Controls/ToolTip.h>

#include <lite/History/ActionSequence.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QAccessible>
#include <QMouseEvent>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTextDocument>
#include <QTouchEvent>
#include <QtTest/QTest>
#include <qpa/qwindowsysteminterface.h>

using NativePiano::ExistingNoteFixture;
using NativePiano::typeText;

void NativeDesktopTests::inlineTextEditingNavigatesCancelsAndUndoes_data() {
    QTest::addColumn<bool>("touch");
    QTest::newRow("mouse") << false;
    QTest::newRow("touch") << true;
}

void NativeDesktopTests::inlineTextEditingNavigatesCancelsAndUndoes() {
    QFETCH(bool, touch);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize(38400);
    if (QTest::currentTestFailed())
        return;
    fixture.addSecondNote();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    auto *first = fixture.clip->findNoteById(fixture.noteId);
    auto *second = fixture.clip->findNoteById(fixture.secondNoteId);
    QVERIFY(first && second);
    QVERIFY(fixture.runtime().notes().setPronunciation(
        fixture.command(), Automation::ClipId(fixture.clip->id()), Automation::NoteId(first->id()),
        true, QStringLiteral("la")));
    historyManager->reset();
    auto *touchDevice = QTest::createTouchDevice();
    auto touchSequence = QTest::touchEvent(canvas.window(), touchDevice, false);
    const auto cancelPointer = qScopeGuard([&] {
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(canvas.window(), &deactivate);
    });
    const auto beginEditing = [&](const QPoint &position, const QString &role) {
        QVERIFY(canvas.boundingRect().toRect().contains(position));
        if (touch) {
            for (int tap = 0; tap < 2; ++tap) {
                touchSequence.press(0, position).commit();
                touchSequence.release(0, position).commit();
            }
        } else {
            QTest::mouseDClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, position);
            QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, position);
        }
        auto *edit =
            canvas.findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
        QVERIFY(edit);
        QTRY_VERIFY(edit->isVisible() && edit->hasActiveFocus());
        const auto *accessible = QAccessible::queryAccessibleInterface(edit);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name),
                 QCoreApplication::translate("PianoRollCanvasItem", role.toUtf8().constData()));
    };
    beginEditing(fixture.pointFor(720, 60), QStringLiteral("Lyric"));
    if (QTest::currentTestFailed())
        return;
    auto *edit =
        canvas.findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
    QCOMPARE(edit->property("text").toString(), QStringLiteral("la"));
    if (touch) {
        const auto version = fixture.runtime().documentVersion();
        const auto *undoBeforeTouch = historyManager->nextUndoEntry();
        const auto view = canvas.viewState();
        const auto left = edit->mapToScene({3, edit->height() / 2}).toPoint();
        const auto right = edit->mapToScene({edit->width() - 4, edit->height() / 2}).toPoint();
        for (const bool cancel : {true, false}) {
            touchSequence.press(0, right).commit();
            touchSequence.release(0, right).commit();
            QCOMPARE(edit->property("selectedText").toString(), QString());

            touchSequence.press(0, right).commit();
            touchSequence.move(0, left).commit();
            QTRY_COMPARE(edit->property("selectedText").toString(), QStringLiteral("la"));
            if (cancel) {
                QWindowSystemInterface::handleTouchCancelEvent<
                    QWindowSystemInterface::SynchronousDelivery>(canvas.window(), touchDevice);
            } else {
                touchSequence.release(0, left).commit();
                QCOMPARE(edit->property("selectedText").toString(), QStringLiteral("la"));
            }
            QVERIFY(edit->isVisible() && edit->hasActiveFocus());
            QCOMPARE(canvas.viewState(), view);
            QCOMPARE(fixture.runtime().documentVersion(), version);
            QCOMPARE(historyManager->nextUndoEntry(), undoBeforeTouch);
            QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
        }
    }
    QTest::keySequence(canvas.window(), QKeySequence::SelectAll);
    typeText(canvas.window(), "hello world");
    QTest::keyClick(canvas.window(), Qt::Key_Tab);
    QCOMPARE(first->lyric(), QStringLiteral("hello world"));
    QTRY_VERIFY(edit->isVisible() && edit->hasActiveFocus());
    QCOMPARE(edit->property("text").toString(), QStringLiteral("li"));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{second->id()});
    QTest::keySequence(canvas.window(), QKeySequence::SelectAll);
    typeText(canvas.window(), "world");
    QTest::keyClick(canvas.window(), Qt::Key_Backtab);
    QCOMPARE(second->lyric(), QStringLiteral("world"));
    QTRY_VERIFY(edit->isVisible() && edit->hasActiveFocus());
    QCOMPARE(edit->property("text").toString(), QStringLiteral("hello world"));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{first->id()});
    const auto beforeCancel = fixture.runtime().documentVersion();
    QTest::keySequence(canvas.window(), QKeySequence::SelectAll);
    typeText(canvas.window(), "discard this");
    QTest::keyClick(canvas.window(), Qt::Key_Escape);
    QTRY_VERIFY(!edit->isVisible());
    QCOMPARE(first->lyric(), QStringLiteral("hello world"));
    QCOMPARE(fixture.runtime().documentVersion(), beforeCancel);
    const auto contentBeforeHover = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    const auto *undoBeforeHover = historyManager->nextUndoEntry();
    QVERIFY(canvas.setViewScale(0.5, 2.0));
    QCOMPARE(canvas.scaleX(), 0.5);
    QVERIFY(canvas.centerAt(1920, 60));
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    auto *tooltip = canvas.findChild<ToolTip *>();
    QVERIFY(tooltip);
    QSignalSpy hoverCleared(&canvas, &PianoRollCanvasItem::keyHoverCleared);
    QSignalSpy keyHovered(&canvas, &PianoRollCanvasItem::keyHovered);
    const auto hoverAt = [&](const QPoint &position) {
        TestSupport::hoverWindowAtGlobal(*canvas.window(), canvas.mapToGlobal(position).toPoint());
    };
    hoverAt(fixture.pointFor(720, 60));
    QTRY_VERIFY2(tooltip->isVisible(), qPrintable(recentInput.join('\n')));
    QTextDocument tooltipText;
    tooltipText.setHtml(tooltip->title());
    QCOMPARE(tooltipText.toPlainText(), first->lyric());
    const auto clears = hoverCleared.size();
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(canvas.window(), &leave);
    QCOMPARE(hoverCleared.size(), clears + 1);
    QCOMPARE(canvas.cursor().shape(), Qt::ArrowCursor);
    QTRY_VERIFY(!tooltip->isVisible());
    const auto hovers = keyHovered.size();
    hoverAt(fixture.pointFor(720, 60));
    QTRY_VERIFY(tooltip->isVisible());
    QVERIFY(keyHovered.size() > hovers);
    QCOMPARE(keyHovered.last().first().toInt(), 60);
    hoverAt(QPoint(-20, canvas.height() / 2));
    QTRY_VERIFY(!tooltip->isVisible());
    QCOMPARE(fixture.runtime().documentVersion(), beforeCancel);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), contentBeforeHover);
    QCOMPARE(historyManager->nextUndoEntry(), undoBeforeHover);
    QVERIFY(canvas.setViewScale(1.0, 1.0));
    QVERIFY(canvas.centerAt(1920, 60));
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    historyManager->undo();
    QCOMPARE(second->lyric(), QStringLiteral("li"));
    historyManager->undo();
    QCOMPARE(first->lyric(), QStringLiteral("la"));
    QVERIFY(!historyManager->canUndo());

    {
        const auto beforeMode = fixture.runtime().documentVersion();
        const auto beforeModeContent =
            TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
        beginEditing(fixture.pointFor(720, 60), QStringLiteral("Lyric"));
        if (QTest::currentTestFailed())
            return;
        QTest::keySequence(canvas.window(), QKeySequence::SelectAll);
        typeText(canvas.window(), "committed on tool change");
        QCOMPARE(fixture.runtime().documentVersion(), beforeMode);
        canvas.setEditMode(ClipEditorGlobal::DrawNote);
        QTRY_VERIFY(!edit->isVisible());
        QCOMPARE(first->lyric(), QStringLiteral("committed on tool change"));
        QCOMPARE(second->lyric(), QStringLiteral("li"));
        QCOMPARE(fixture.runtime().documentVersion().revision, beforeMode.revision + 1);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;

        const auto committedText = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
        const auto drawFrom = fixture.pointFor(2400, 64);
        const auto drawTo = fixture.pointFor(2880, 64);
        QVERIFY(canvas.boundingRect().toRect().contains(drawFrom) && canvas.boundingRect().toRect().contains(drawTo));
        QTest::mousePress(canvas.window(), Qt::LeftButton, Qt::NoModifier, drawFrom);
        QTest::mouseMove(canvas.window(), drawTo);
        QCOMPARE(fixture.clip->notes().count(), 2);
        QTest::mouseRelease(canvas.window(), Qt::LeftButton, Qt::NoModifier, drawTo);
        QCOMPARE(fixture.clip->notes().count(), 3);
        QCOMPARE(fixture.runtime().documentVersion().revision, beforeMode.revision + 2);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QVERIFY(fixture.runtime().history().undo(fixture.command()));
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), committedText);
        QVERIFY(fixture.runtime().history().undo(fixture.command()));
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), beforeModeContent);
        QVERIFY(!historyManager->canUndo());
        canvas.setEditMode(ClipEditorGlobal::Select);
        fixture.waitForFrame();
        if (QTest::currentTestFailed())
            return;
    }

    {
        const auto defaults = appOptions->general()->defaultLyrics;
        const auto restoreDefaults =
            qScopeGuard([&] { appOptions->general()->defaultLyrics = defaults; });
        appOptions->general()->defaultLyrics[QStringLiteral("eng")] = QStringLiteral("ah");
        const auto beforeEmpty = fixture.runtime().documentVersion();
        const auto contentBeforeEmpty =
            TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
        beginEditing(fixture.pointFor(720, 60), QStringLiteral("Lyric"));
        if (QTest::currentTestFailed())
            return;
        QTest::keySequence(canvas.window(), QKeySequence::SelectAll);
        QTest::keyClick(canvas.window(), Qt::Key_Backspace);
        QVERIFY(edit->property("text").toString().isEmpty());
        QTest::keyClick(canvas.window(), Qt::Key_Return);
        QTRY_VERIFY(!edit->isVisible());
        QCOMPARE(first->lyric(), QStringLiteral("ah"));
        QCOMPARE(second->lyric(), QStringLiteral("li"));
        QCOMPARE(fixture.runtime().documentVersion().revision, beforeEmpty.revision + 1);
        QVERIFY(!editSessionManager->hasActiveTransaction());
        historyManager->undo();
        QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel),
                 contentBeforeEmpty);
        QVERIFY(!historyManager->canUndo());
    }

    const auto contentBeforeRemoval =
        TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    beginEditing(fixture.pointFor(720, 60), QStringLiteral("Lyric"));
    if (QTest::currentTestFailed())
        return;
    QTest::keySequence(canvas.window(), QKeySequence::SelectAll);
    typeText(canvas.window(), "discarded after deleting the note");
    const auto pendingText = edit->property("text").toString();
    QVERIFY(fixture.runtime().notes().setPronunciation(
        fixture.command(), Automation::ClipId(fixture.clip->id()), Automation::NoteId(second->id()),
        true, QStringLiteral("lu")));
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(edit->isVisible());
    QCOMPARE(edit->property("text").toString(), pendingText);
    QCOMPARE(first->lyric(), QStringLiteral("la"));
    historyManager->undo();
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), contentBeforeRemoval);
    QVERIFY(edit->isVisible());
    QCOMPARE(edit->property("text").toString(), pendingText);
    const auto beforeRemoval = fixture.runtime().documentVersion();
    QVERIFY(fixture.runtime().notes().removeNotes(fixture.command(),
                                                  Automation::ClipId(fixture.clip->id()),
                                                  {Automation::NoteId(first->id())}));
    const auto afterRemoval = fixture.runtime().documentVersion();
    QCOMPARE(afterRemoval.revision, beforeRemoval.revision + 1);
    const auto removedContent = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    QTRY_VERIFY(!edit->isVisible());
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(fixture.runtime().documentVersion(), afterRemoval);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), removedContent);
    historyManager->undo();
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), contentBeforeRemoval);
    QCOMPARE(fixture.clip->findNoteById(fixture.noteId), first);
    QVERIFY(!historyManager->canUndo());

    const auto pronunciationPosition =
        fixture.pointFor(720, 60) +
        QPoint(0, qRound(ClipEditorGlobal::noteHeight * canvas.scaleY() / 2.0) + 8);
    beginEditing(pronunciationPosition, QStringLiteral("Pronunciation"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(edit->property("text").toString(), QStringLiteral("la"));
    QTest::keySequence(canvas.window(), QKeySequence::SelectAll);
    typeText(canvas.window(), "lu");
    QTest::keyClick(canvas.window(), Qt::Key_Return);
    QTRY_VERIFY(!edit->isVisible());
    QCOMPARE(first->pronunciation().edited, QStringLiteral("lu"));
    QCOMPARE(first->pronunciation().result(), QStringLiteral("lu"));
    historyManager->undo();
    QCOMPARE(first->pronunciation().result(), QStringLiteral("la"));
    QVERIFY(!first->pronunciation().isEdited());
    QVERIFY(!historyManager->canUndo());
    beginEditing(pronunciationPosition, QStringLiteral("Pronunciation"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(edit->property("text").toString(), QStringLiteral("la"));
    QTest::keyClick(canvas.window(), Qt::Key_Escape);
}

void NativeDesktopTests::contextMenuTargetsRespectPronunciationAndSelection() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize();
    if (QTest::currentTestFailed())
        return;
    fixture.addSecondNote();
    if (QTest::currentTestFailed())
        return;
    auto &canvas = *fixture.canvas;
    QVERIFY(fixture.runtime().notes().setPronunciation(
        fixture.command(), Automation::ClipId(fixture.clip->id()),
        Automation::NoteId(fixture.noteId), true, QStringLiteral("la")));
    historyManager->reset();
    const auto before = fixture.runtime().documentVersion();
    QList<PianoRollMenuContext> menus;
    connect(&canvas, &PianoRollCanvasItem::contextMenuRequested, &canvas,
            [&](const PianoRollMenuContext &menu) { menus.append(menu); });
    const auto requestAt = [&](const QPoint &position) {
        QVERIFY(canvas.boundingRect().toRect().contains(position));
        const auto count = menus.size();
        QContextMenuEvent event(QContextMenuEvent::Mouse, position, canvas.mapToGlobal(position).toPoint());
        QApplication::sendEvent(canvas.window(), &event);
        QCOMPARE(menus.size(), count + 1);
    };
    const auto first = fixture.pointFor(720, 60);
    const auto second = fixture.pointFor(1440, 62);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, first);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::ControlModifier, second);
    const auto selected = appStatus->selectedNotes.get();
    QCOMPARE(selected.size(), 2);
    requestAt(first);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(menus.last().target, PianoRollMenuContext::Target::Note);
    QCOMPARE(menus.last().noteId, fixture.noteId);
    QCOMPARE(menus.last().selectedNoteIds, selected);
    QVERIFY(!menus.last().pronunciationTarget);
    QCOMPARE(appStatus->selectedNotes.get(), selected);

    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, fixture.pointFor(2000, 70));
    QVERIFY(appStatus->selectedNotes.get().isEmpty());
    const auto pronunciation =
        first + QPoint(0, qRound(ClipEditorGlobal::noteHeight * canvas.scaleY() / 2.0) + 8);
    canvas.setEditMode(ClipEditorGlobal::DrawNote);
    QTest::mouseClick(canvas.window(), Qt::LeftButton, Qt::NoModifier, pronunciation);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
    QCOMPARE(fixture.clip->notes().count(), 2);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    requestAt(pronunciation);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(menus.last().pronunciationTarget);
    QCOMPARE(menus.last().target, PianoRollMenuContext::Target::Note);
    QCOMPARE(menus.last().noteId, fixture.noteId);
    QCOMPARE(menus.last().selectedNoteIds, QList<int>{fixture.noteId});
    QCOMPARE(menus.last().noteLanguage, QStringLiteral("eng"));
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{fixture.noteId});
    requestAt(fixture.pointFor(2000, 70));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(menus.last().target, PianoRollMenuContext::Target::Background);
    QCOMPARE(menus.last().keyIndex, 70);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}
