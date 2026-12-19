#include "tst_application_gui.h"
#include "../TestSupport/RenderedColors.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickPianoCoordinates.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Global/ControllerGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/Common/TimelineItem.h"

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Theme/ThemeManager.h>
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
    bool hasTimelineIndicator(const QImage &image, int tick, int visibleTicks, ThemeToken status) {
        if (image.isNull())
            return false;
        const auto x = qRound(double(tick) * image.width() / visibleTicks);
        const auto region = image.copy(x - 4, image.height() - 3, 9, 3);
        const auto color = ThemeManager::instance()->semanticColor(status);
        return TestSupport::countColor(region, color) >= region.width();
    }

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
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 3);
    const auto *first = notes.at(0);
    const auto *second = notes.at(1);
    const auto *third = notes.at(2);
    QVERIFY(singingClip->noteInferenceErrors().isEmpty());
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    const auto badgeCenter = pointFor(first->localStart(), 60.5) + QPoint(10, -9);
    const QRect badgeRect(badgeCenter - QPoint(4, 4), QSize(9, 9));
    QVERIFY(canvas.mapRectToScene(canvas.boundingRect()).contains(badgeRect));
    const auto captureBadge = [&] { return TestSupport::grabQuickRect(window, badgeRect); };
    const auto cleanBadge = captureBadge();
    QVERIFY(!cleanBadge.isNull());
    const auto badgeChanged = [&] {
        const auto badge = captureBadge();
        return badge.size() == cleanBadge.size() && badge != cleanBadge;
    };
    QQuickWindow feedback;
    feedback.resize(900, 40);
    feedback.create();
    auto *timeline = new TimelineItem(feedback.contentItem());
    timeline->setSize(feedback.size());
    const auto timelineStart = singingClip->start();
    timeline->setTimeRange(timelineStart, timelineStart + 3840);
    timeline->setDataContext(singingClip);
    const auto failureVisible = [&] {
        return hasTimelineIndicator(feedback.grabWindow(), 720, 3840, ThemeToken::TimelineTaskFailed);
    };
    QVERIFY(!failureVisible());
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
    QVERIFY(badgeChanged());
    if (allNotesOverlap) {
        QVERIFY(singingClip->pieces().isEmpty());
        QVERIFY(!singingClip->skippedPhraseRanges().isEmpty());
        QVERIFY(failureVisible());
    }
    QCOMPARE(historyManager->nextUndoEntry(), editEntry);
    const auto overlappingVersion = runtime.documentVersion();
    const auto overlappingProject = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undoEntry = historyManager->nextUndoEntry();
    const auto selected = appStatus->selectedNotes.get();
    const auto visibleErrorToolTip = [&]() -> ToolTip * {
        for (auto *tip : canvas.findChildren<ToolTip *>())
            if (tip->isVisible() && plainText(tip->title()) == QStringLiteral("Overlapping note"))
                return tip;
        return nullptr;
    };
    QTest::mouseMove(&window, pointFor(1800, 66));
    QTest::mouseMove(&window, badgeCenter);
    QTRY_VERIFY(visibleErrorToolTip());
    auto *tip = visibleErrorToolTip();
    QCOMPARE(plainText(tip->message().value(0)),
             QStringLiteral("This note overlaps another note and is ignored"));
    QTest::mouseMove(&window, pointFor(1800, 66));
    QTRY_VERIFY(!visibleErrorToolTip());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, badgeCenter);
    QTRY_VERIFY(visibleErrorToolTip());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(appStatus->selectedNotes.get(), selected);
    QCOMPARE(runtime.documentVersion(), overlappingVersion);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), overlappingProject);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);

    QVERIFY(runtime.history().undo(commandContext()));
    QTRY_VERIFY_WITH_TIMEOUT(singingClip->noteInferenceErrors().isEmpty() && inferenceSettled(),
                             15000);
    QCOMPARE(captureBadge(), cleanBadge);
    QTRY_VERIFY(!visibleErrorToolTip());
    if (allNotesOverlap) {
        QVERIFY(singingClip->skippedPhraseRanges().isEmpty());
        QTRY_VERIFY(!failureVisible());
    }
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), cleanProject);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QTRY_VERIFY_WITH_TIMEOUT(
        singingClip->noteInferenceErrors().contains(first->id()) && inferenceSettled(), 15000);
    QVERIFY(badgeChanged());
    if (allNotesOverlap) {
        QVERIFY(singingClip->pieces().isEmpty());
        QVERIFY(!singingClip->skippedPhraseRanges().isEmpty());
        QVERIFY(failureVisible());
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
    window.create();

    const auto xAt = [](const QImage &frame, int tick) {
        return qRound(double(tick) * frame.width() / visibleTicks);
    };
    const auto feedback = [&](const QImage &frame, int start, ThemeToken status) {
        return hasTimelineIndicator(frame, start + 720, visibleTicks, status);
    };
    const auto previousFailed = [&](const QImage &frame) {
        return feedback(frame, previousStart, ThemeToken::TimelineTaskFailed);
    };
    const auto currentPending = [&](const QImage &frame) {
        return feedback(frame, currentStart, ThemeToken::TimelineTaskPending);
    };
    const auto currentReady = [&](const QImage &frame) {
        return feedback(frame, currentStart, ThemeToken::TimelineTaskSuccess);
    };

    const auto blank = window.grabWindow();
    QVERIFY(!blank.isNull());
    QVERIFY(!previousFailed(blank) && !currentPending(blank) && !currentReady(blank));
    timeline->setDataContext(previous.get());
    const auto oldFrame = window.grabWindow();
    QVERIFY(previousFailed(oldFrame) && !currentPending(oldFrame));
    timeline->setDataContext(current.get());
    const auto currentFrame = window.grabWindow();
    QVERIFY(!previousFailed(currentFrame) && currentPending(currentFrame));

    oldPiece->acousticInferStatus = Success;
    previous->removeAllPieces();
    const auto afterRemoval = window.grabWindow();
    QVERIFY(!previousFailed(afterRemoval) && currentPending(afterRemoval));
    currentPiece->acousticInferStatus = Success;
    QTRY_VERIFY(currentReady(window.grabWindow()));

    constexpr int playheadTick = 1560;
    const auto stopped = window.grabWindow();
    timeline->setPlaybackPosition(playheadTick);
    const auto playing = window.grabWindow();
    const auto markerWidth = qRound(16 * window.effectiveDevicePixelRatio());
    const QRect marker(xAt(playing, playheadTick) - markerWidth / 2, 0,
                       markerWidth, playing.height());
    QVERIFY(playing.copy(marker) != stopped.copy(marker));
    QVERIFY(!previousFailed(playing) && currentReady(playing));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), document);
    QCOMPARE(context->m_coreRuntime->documentVersion(), version);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
}
