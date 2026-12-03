#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Global/ControllerGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/NoteView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsViewHelper.h"
#include "UI/Views/Common/TimelineItem.h"

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/Tasking/TaskManager.h>

#include <QQuickWindow>
#include <QTextDocument>
#include <QtTest/QTest>

#include <algorithm>

namespace {
    QString plainText(const QString &text) {
        QTextDocument document;
        document.setHtml(text);
        return document.toPlainText();
    }
}

void ApplicationGuiTests::inferenceErrorBadgesExplainOverlapsAndFollowUndo_data() {
    QTest::addColumn<bool>("allNotesOverlap");
    QTest::newRow("partially-overlapping-phrase") << false;
    QTest::newRow("entire-phrase-excluded") << true;
}

void ApplicationGuiTests::inferenceErrorBadgesExplainOverlapsAndFollowUndo() {
    QFETCH(bool, allNotesOverlap);
    createLyricSelection(480);
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 3);
    const auto *first = notes.at(0);
    const auto *second = notes.at(1);
    const auto *third = notes.at(2);
    const auto *firstItem = sceneNote(first->id());
    QVERIFY(firstItem);
    QVERIFY(singingClip->noteInferenceErrors().isEmpty());
    QVERIFY(!firstItem->hasInferenceError());
    const auto badgeRect =
        view->mapFromScene(firstItem->mapRectToScene(
                               PianoRollGraphicsViewHelper::noteErrorBadgeRect(firstItem->rect())))
            .boundingRect();
    QVERIFY(view->viewport()->rect().contains(badgeRect));
    const auto cleanBadge = view->viewport()->grab(badgeRect).toImage();
    QQuickWindow feedback;
    feedback.resize(900, 40);
    feedback.create();
    auto *timeline = new TimelineItem(feedback.contentItem());
    timeline->setSize(feedback.size());
    const auto timelineStart = singingClip->start();
    timeline->setTimeRange(timelineStart, timelineStart + 3840);
    timeline->setDataContext(singingClip);
    const auto indicatorColor = [&] {
        const auto image = feedback.grabWindow();
        return image.pixelColor(qRound(720.0 * image.width() / 3840), image.height() - 1);
    };
    const auto cleanIndicator = indicatorColor();
    const auto failedIndicator = timeline->pieceFailedColor();
    QVERIFY(cleanIndicator != failedIndicator);
    const auto cleanProject = TestSupport::projectSnapshot(*context->m_appModel);
    const auto initialVersion = runtime.documentVersion();
    const auto inferenceSettled = [&] {
        if (!taskManager->tasks().isEmpty())
            return false;
        if (singingClip->pieces().isEmpty())
            return allNotesOverlap && singingClip->noteInferenceErrors().size() == notes.size();
        return std::all_of(singingClip->pieces().cbegin(), singingClip->pieces().cend(),
                           [](const InferPiece *piece) {
                               return piece->state == QStringLiteral("Acoustic.Awaiting") ||
                                      piece->state == QStringLiteral("Ready");
                           });
    };
    QList<Automation::NoteId> moved{Automation::NoteId(second->id())};
    if (allNotesOverlap)
        moved.append(Automation::NoteId(third->id()));
    QVERIFY(runtime.notes().moveNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                      moved, allNotesOverlap ? -600 : -240, 0));
    QCOMPARE(runtime.documentVersion().revision, initialVersion.revision + 1);
    const auto *editEntry = historyManager->nextUndoEntry();
    QVERIFY(editEntry);
    QTRY_VERIFY_WITH_TIMEOUT(singingClip->noteInferenceErrors().contains(first->id()) &&
                                 singingClip->noteInferenceErrors().contains(second->id()) &&
                                 inferenceSettled(),
                             15000);
    QCOMPARE(singingClip->noteInferenceErrors().value(first->id()).reason,
             NoteInferenceIssueReason::Overlapped);
    QCOMPARE(singingClip->noteInferenceErrors().contains(third->id()), allNotesOverlap);
    QVERIFY(firstItem->hasInferenceError());
    QVERIFY(sceneNote(second->id())->hasInferenceError());
    QCOMPARE(sceneNote(third->id())->hasInferenceError(), allNotesOverlap);
    QVERIFY(view->viewport()->grab(badgeRect).toImage() != cleanBadge);
    if (allNotesOverlap) {
        QVERIFY(singingClip->pieces().isEmpty());
        QVERIFY(!singingClip->skippedPhraseRanges().isEmpty());
        QTRY_COMPARE(indicatorColor(), failedIndicator);
    }
    QCOMPARE(historyManager->nextUndoEntry(), editEntry);
    const auto overlappingVersion = runtime.documentVersion();
    const auto overlappingProject = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undoEntry = historyManager->nextUndoEntry();
    const auto selected = appStatus->selectedNotes.get();
    const auto visibleErrorToolTip = [&]() -> ToolTip * {
        for (auto *tip : view->findChildren<ToolTip *>())
            if (tip->isVisible() && plainText(tip->title()) == QStringLiteral("Overlapping note"))
                return tip;
        return nullptr;
    };
    const auto badgeCenter = badgeRect.center();
    QTest::mouseMove(view->viewport(), pointFor(1800, 66));
    QTest::mouseMove(view->viewport(), badgeCenter);
    QTRY_VERIFY(visibleErrorToolTip());
    auto *tip = visibleErrorToolTip();
    QCOMPARE(plainText(tip->message().value(0)),
             QStringLiteral("This note overlaps another note and is ignored"));
    QTest::mouseMove(view->viewport(), pointFor(1800, 66));
    QTRY_VERIFY(!visibleErrorToolTip());
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, badgeCenter);
    QTRY_VERIFY(visibleErrorToolTip());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->selectedNotes.get(), selected);
    QCOMPARE(runtime.documentVersion(), overlappingVersion);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), overlappingProject);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);

    QVERIFY(runtime.history().undo(commandContext()));
    QTRY_VERIFY_WITH_TIMEOUT(singingClip->noteInferenceErrors().isEmpty() && inferenceSettled(),
                             15000);
    QVERIFY(!firstItem->hasInferenceError());
    QVERIFY(!sceneNote(second->id())->hasInferenceError());
    QTRY_VERIFY(!visibleErrorToolTip());
    if (allNotesOverlap) {
        QVERIFY(singingClip->skippedPhraseRanges().isEmpty());
        QTRY_COMPARE(indicatorColor(), cleanIndicator);
    }
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), cleanProject);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QTRY_VERIFY_WITH_TIMEOUT(
        singingClip->noteInferenceErrors().contains(first->id()) && inferenceSettled(), 15000);
    QVERIFY(firstItem->hasInferenceError());
    if (allNotesOverlap) {
        QVERIFY(singingClip->pieces().isEmpty());
        QVERIFY(!singingClip->skippedPhraseRanges().isEmpty());
        QTRY_COMPARE(indicatorColor(), failedIndicator);
    }
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), overlappingProject);
}

void ApplicationGuiTests::timelineContextSwitchKeepsCurrentInferenceFeedback() {
    const auto createClip = [&](int start) {
        auto *note = new Note;
        note->setLocalStart(480);
        note->setLength(480);
        note->setLyric(QStringLiteral("a"));
        PhonemeName vowel;
        vowel.language = QStringLiteral("eng");
        vowel.name = QStringLiteral("a");
        vowel.isOnset = true;
        note->setPhonemeNameSeq(Note::Original, {vowel});
        auto clip = std::make_unique<SingingClip>(QList{note});
        clip->setStart(start);
        clip->setLength(1440);
        clip->reSegment(context->m_appModel->timeline());
        return clip;
    };
    constexpr int previousStart = 0, currentStart = 1920, visibleTicks = 3840;
    auto previous = createClip(previousStart);
    auto current = createClip(currentStart);
    QCOMPARE(previous->pieces().size(), 1);
    QCOMPARE(current->pieces().size(), 1);
    const auto document = TestSupport::projectSnapshot(*context->m_appModel);
    const auto version = context->m_coreRuntime->documentVersion();
    const auto *undo = historyManager->nextUndoEntry();
    auto *oldPiece = previous->pieces().first();
    auto *currentPiece = current->pieces().first();
    oldPiece->acousticInferStatus = Failed;
    currentPiece->acousticInferStatus = Pending;
    QQuickWindow window;
    window.resize(900, 40);
    auto *timeline = new TimelineItem(window.contentItem());
    timeline->setSize(window.size());
    timeline->setTimeRange(0, visibleTicks);
    timeline->setPlaybackPosition(-480);
    const QColor markerColor(214, 73, 161);
    timeline->setPlayheadColor(markerColor);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    const auto xAt = [](const QImage &frame, int tick) {
        return qRound(double(tick) * frame.width() / visibleTicks);
    };
    const auto feedback = [&](const QImage &frame) {
        if (frame.isNull())
            return std::pair<QRgb, QRgb>();
        const int y = frame.height() - 1;
        return std::pair(frame.pixel(xAt(frame, previousStart + 720), y),
                         frame.pixel(xAt(frame, currentStart + 720), y));
    };
    const auto readFeedback = [&] { return feedback(window.grabWindow()); };
    const auto blankFrame = window.grabWindow();
    QVERIFY(!blankFrame.isNull());
    const auto blank = feedback(blankFrame);
    const auto failed = timeline->pieceFailedColor().rgba();
    const auto pending = timeline->piecePendingColor().rgba();
    const auto success = timeline->pieceSuccessColor().rgba();
    QVERIFY(failed != blank.first && pending != blank.second && success != blank.second);

    timeline->setDataContext(previous.get());
    QTRY_COMPARE(readFeedback(), std::pair(failed, blank.second));
    timeline->setDataContext(current.get());
    QTRY_COMPARE(readFeedback(), std::pair(blank.first, pending));

    oldPiece->acousticInferStatus = Success;
    previous->removeAllPieces();
    QCOMPARE(readFeedback(), std::pair(blank.first, pending));
    currentPiece->acousticInferStatus = Success;
    const auto currentFeedback = std::pair(blank.first, success);
    QTRY_COMPARE(readFeedback(), currentFeedback);

    constexpr int playheadTick = 1560;
    const auto hasPlayhead = [&](const QImage &frame) {
        if (frame.isNull())
            return false;
        const int x = xAt(frame, playheadTick);
        for (int y = 0; y < frame.height(); ++y)
            if (frame.pixel(x, y) == markerColor.rgba())
                return true;
        return false;
    };
    QVERIFY(!hasPlayhead(window.grabWindow()));
    timeline->setPlaybackPosition(playheadTick);
    const auto showsFrameWithCurrentFeedback = [&] {
        const auto frame = window.grabWindow();
        return hasPlayhead(frame) && feedback(frame) == currentFeedback;
    };
    QTRY_VERIFY(showsFrameWithCurrentFeedback());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), document);
    QCOMPARE(context->m_coreRuntime->documentVersion(), version);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
}
