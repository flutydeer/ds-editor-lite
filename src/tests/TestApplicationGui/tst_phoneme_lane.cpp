#include "tst_application_gui.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/ProjectSnapshot.h"
#include "../TestSupport/RenderedColors.h"
#include "../TestSupport/ThreadPoolBarrier.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "Modules/Inference/InferController.h"
#include "UI/Views/ClipEditor/PianoRoll/PhonemeItem.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QtTest/QTest>

#include <algorithm>

void ApplicationGuiTests::phonemeBoundaryDragCommitsAndUndoRestoresOffsets() {
    createLyricSelection(480);
    if (QTest::currentTestFailed())
        return;
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 3);
    auto &runtime = *context->m_coreRuntime;
    QQuickWindow window;
    PhonemeItem phonemes(window.contentItem());
    phonemes.setSize({960, 100});
    phonemes.setDataContext(singingClip);
    constexpr int viewStart = 0;
    constexpr int viewEnd = 2400;
    phonemes.setTimeRange(viewStart, viewEnd);
    const auto cursor = QCursor::pos();
    const auto detach = qScopeGuard([&] {
        phonemes.setDataContext(nullptr);
        QCursor::setPos(cursor);
    });
    TestSupport::showQuickEditorWindow(window, {960, 100});
    QVERIFY(phonemes.isVisible());
    const auto phonemeTimingsReady = [&] {
        const auto pieces = singingClip->pieces();
        return !pieces.isEmpty() && taskManager->tasks().isEmpty() &&
               std::all_of(pieces.cbegin(), pieces.cend(), [](const InferPiece *piece) {
                   return !piece->dirty && (piece->state == QStringLiteral("Acoustic.Awaiting") ||
                                            piece->state == QStringLiteral("Ready"));
               });
    };
    QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
    const auto phonemeTick = [&](const Note *note, const qsizetype index) {
        return qRound(appModel->msToTick(appModel->tickToMs(note->globalStart()) +
                                         note->phonemeOffsetSeq().result().at(index)));
    };
    const auto beforeZoomedOutInput = runtime.documentVersion();
    const auto beforeZoomedOutModel = TestSupport::projectSnapshot(*appModel);
    const auto *zoomedOutNote = notes.at(1);
    QVERIFY(!zoomedOutNote->phonemeOffsetSeq().result().isEmpty());
    phonemes.setTimeRange(0, 19200);
    const auto blockedPosition =
        QPoint(qRound(phonemeTick(zoomedOutNote, 0) * phonemes.width() / 19200.0), 50);
    QVERIFY(phonemes.contains(blockedPosition));
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, blockedPosition);
    const bool startedTransaction = editSessionManager->hasActiveTransaction();
    QTest::mouseMove(&window, blockedPosition + QPoint(20, 0));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, blockedPosition + QPoint(20, 0));
    QVERIFY(!startedTransaction);
    QCOMPARE(runtime.documentVersion(), beforeZoomedOutInput);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), beforeZoomedOutModel);
    phonemes.setTimeRange(viewStart, viewEnd);
    const auto positionAtTick = [&](int tick) {
        return QPoint(qRound((tick - viewStart) * phonemes.width() / double(viewEnd - viewStart)),
                      50);
    };
    const auto hoverBoundary = [&](QPoint point) {
        TestSupport::hoverWindowAtGlobal(window, window.mapToGlobal(point));
        QCOMPARE(phonemes.cursor().shape(), Qt::SizeHorCursor);
    };
    {
        const auto *note = notes.at(1);
        const auto original = note->phonemeOffsetSeq();
        const auto before = runtime.documentVersion();
        const auto press = positionAtTick(phonemeTick(note, 0));
        const auto release = press + QPoint(14, 0);
        QSignalSpy hintHidden(&phonemes, &PhonemeItem::durationHintHidden);
        enum class Interruption { HideLane, HideWindow, RemoveFromScene, ChangeClip };
        for (const auto interruption : {Interruption::HideLane, Interruption::HideWindow,
                                        Interruption::RemoveFromScene, Interruption::ChangeClip}) {
            hoverBoundary(press);
            if (QTest::currentTestFailed())
                return;
            QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, press);
            bool pressed = true;
            const auto releaseOnFailure = qScopeGuard([&] {
                if (pressed)
                    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, release);
            });
            QVERIFY(editSessionManager->hasActiveTransaction());
            QTest::mouseMove(&window, release);
            hintHidden.clear();
            switch (interruption) {
                case Interruption::HideLane:
                    phonemes.setVisible(false);
                    break;
                case Interruption::HideWindow:
                    window.hide();
                    break;
                case Interruption::RemoveFromScene:
                    phonemes.setParentItem(nullptr);
                    break;
                case Interruption::ChangeClip:
                    phonemes.setDataContext(nullptr);
                    break;
            }
            QVERIFY(!hintHidden.isEmpty());
            QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, release);
            pressed = false;
            QVERIFY(!editSessionManager->hasActiveTransaction());
            QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
            QCOMPARE(note->phonemeOffsetSeq().serialize(), original.serialize());
            QCOMPARE(runtime.documentVersion(), before);
            QVERIFY(!historyManager->canUndo());
            phonemes.setParentItem(window.contentItem());
            phonemes.setDataContext(singingClip);
            phonemes.setVisible(true);
            if (interruption == Interruption::HideWindow) {
                TestSupport::showQuickEditorWindow(window, {960, 100});
                if (QTest::currentTestFailed())
                    return;
            }
        }
    }
    const auto dragAndUndo = [&](Note *note, const qsizetype index, const int requestedTick,
                                 const int expectedTick) {
        const auto original = note->phonemeOffsetSeq();
        const auto names = note->phonemeNameSeq().result();
        QVERIFY(!original.isEdited());
        const auto press = positionAtTick(phonemeTick(note, index));
        const auto release = positionAtTick(requestedTick);
        QVERIFY(phonemes.contains(press));
        QVERIFY(phonemes.contains(release));
        const auto before = runtime.documentVersion();
        hoverBoundary(press);
        if (QTest::currentTestFailed())
            return;
        bool pressed = true;
        const auto releaseOnFailure = qScopeGuard([&] {
            if (pressed) {
                phonemes.cancelDrag();
                QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, press);
            }
        });
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, press);
        QVERIFY(editSessionManager->hasActiveTransaction());
        QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::Phoneme);
        QMouseEvent move(QEvent::MouseMove, QPointF(release),
                         QPointF(phonemes.mapToGlobal(release)), Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QApplication::sendEvent(&window, &move);
        QCOMPARE(note->phonemeOffsetSeq().result(), original.result());
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, release);
        pressed = false;
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
        const auto changed = note->phonemeOffsetSeq().edited;
        QCOMPARE(changed.size(), original.result().size());
        QVERIFY2(qAbs(phonemeTick(note, index) - expectedTick) <= 2,
                 qPrintable(QStringLiteral("Phoneme tick %1, expected %2")
                                .arg(phonemeTick(note, index))
                                .arg(expectedTick)));
        for (qsizetype phone = 0; phone < changed.size(); ++phone) {
            if (phone != index)
                QCOMPARE(changed.at(phone), original.result().at(phone));
        }
        QCOMPARE(note->phonemeNameSeq().result(), names);
        QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        QVERIFY(runtime.history().undo(commandContext()));
        // Rebuilding the dirty phrase is queued and can briefly leave the task list empty.
        QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
        QCOMPARE(note->phonemeOffsetSeq().result(), original.result());
        QVERIFY(!note->phonemeOffsetSeq().isEdited());
        QVERIFY(!historyManager->canUndo());
        QVERIFY(runtime.history().redo(commandContext()));
        QCOMPARE(note->phonemeOffsetSeq().edited, changed);
        QVERIFY(runtime.history().undo(commandContext()));
        QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
        QCOMPARE(note->phonemeOffsetSeq().result(), original.result());
    };
    auto *first = notes.first();
    QVERIFY(first->phonemeOffsetSeq().result().size() >= 2);
    const auto firstStart = phonemeTick(first, 0);
    const auto firstGap = phonemeTick(first, 1) - firstStart;
    QVERIFY(firstGap > 1);
    const auto movedHead = firstStart + qMin(60, firstGap / 2);
    dragAndUndo(first, 0, movedHead, movedHead);
    if (QTest::currentTestFailed())
        return;
    auto *middle = notes.at(1);
    auto *last = notes.last();
    QVERIFY(middle->phonemeOffsetSeq().result().size() >= 2);
    QVERIFY(last->phonemeOffsetSeq().result().size() >= 2);
    const auto vowel = middle->phonemeOffsetSeq().result().size() - 1;
    const auto start = phonemeTick(middle, vowel);
    dragAndUndo(middle, vowel, start + 60, start + 60);
    if (QTest::currentTestFailed())
        return;
    const auto leftBoundary = phonemeTick(middle, vowel - 1);
    dragAndUndo(middle, vowel, qMax(0, leftBoundary - 120), leftBoundary);
    if (QTest::currentTestFailed())
        return;
    const auto middleEnd = middle->globalStart() + middle->length();
    const auto rightBoundary = qMin(phonemeTick(last, 0), middleEnd);
    dragAndUndo(middle, vowel, middleEnd + 120, rightBoundary);
    if (QTest::currentTestFailed())
        return;
    const auto lastEnd = last->globalStart() + last->length();
    dragAndUndo(last, last->phonemeOffsetSeq().result().size() - 1, lastEnd + 120, lastEnd);
    if (QTest::currentTestFailed())
        return;

    // Hold the next word's manually edited onset in milliseconds while the tempo
    // changes. A fresh duration prediction can keep nearly the same offset in ticks.
    auto neighborOffsets = last->phonemeOffsetSeq().result();
    neighborOffsets.first() = qMin(neighborOffsets.first(), -80);
    QVERIFY(runtime.notes().setPhonemeOffsets(commandContext(),
                                              Automation::ClipId(singingClip->id()),
                                              Automation::NoteId(last->id()), neighborOffsets));
    QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
    const auto boundaryBeforeTempoChange = qMin(phonemeTick(last, 0), middleEnd);
    QVERIFY(runtime.timeline().setTempo(commandContext(), 0, 180));
    QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
    QCOMPARE(last->phonemeOffsetSeq().edited, neighborOffsets);
    historyManager->reset();
    const auto changedRightBoundary = qMin(phonemeTick(last, 0), middleEnd);
    QVERIFY(changedRightBoundary != boundaryBeforeTempoChange);
    dragAndUndo(middle, vowel, middleEnd + 120, changedRightBoundary);
}

void ApplicationGuiTests::phonemeWaveformsLoadAndDiscardResultsAfterChangingClips() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    inferController->startPendingAcousticInference();
    QTRY_VERIFY_WITH_TIMEOUT(std::all_of(singingClip->pieces().cbegin(),
                                         singingClip->pieces().cend(),
                                         [](const InferPiece *piece) {
                                             return piece->acousticInferStatus == Success;
                                         }) &&
                                 taskManager->tasks().isEmpty(),
                             15000);
    const auto pieces = singingClip->pieces();
    QVERIFY(!pieces.isEmpty());
    QVERIFY(!pieces.first()->audioPath.isEmpty());
    const auto pieceId = pieces.first()->id();
    auto &runtime = *context->m_coreRuntime;
    const auto initialVersion = runtime.documentVersion();
    const auto originalModel = TestSupport::projectSnapshot(*context->m_appModel);
    QQuickWindow window;
    PhonemeItem phonemes(window.contentItem());
    phonemes.setSize({960, 100});
    phonemes.setTimeRange(0, 1920);
    QSignalSpy loaded(&phonemes, &PhonemeItem::waveformReady);
    const auto detach = qScopeGuard([&] { phonemes.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(window, {960, 100});
    // The theme may give note boundaries and waveforms the same color.
    // Capture the same notes before decoding so boundaries cannot pass for peaks.
    QImage notesOnly;
    {
        TestSupport::ThreadPoolBarrier decoding;
        QTRY_VERIFY(decoding.ready());
        phonemes.setDataContext(singingClip);
        notesOnly = TestSupport::grabQuickItem(window, phonemes);
        QVERIFY(!notesOnly.isNull());
    }
    QTRY_VERIFY_WITH_TIMEOUT(std::any_of(loaded.cbegin(), loaded.cend(),
                                         [pieceId](const auto &arguments) {
                                             return arguments.first().toInt() == pieceId;
                                         }),
                             10000);
    auto *pool = QThreadPool::globalInstance();
    QVERIFY(pool->waitForDone(5000));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    const auto ink = ThemeManager::instance()->semanticColor(ThemeToken::PhonemeWaveform);
    const auto baseline = TestSupport::countColor(notesOnly, ink);
    const auto waveformMatches = [&](bool visible) {
        const auto image = TestSupport::grabQuickItem(window, phonemes);
        return image.size() == notesOnly.size() &&
               (TestSupport::countColor(image, ink) > baseline + image.width() / 8) == visible;
    };
    QTRY_VERIFY(waveformMatches(true));
    QCOMPARE(runtime.documentVersion(), initialVersion);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    int waveformEnd = 0;
    for (const auto *piece : pieces) {
        waveformEnd = qMax(waveformEnd, singingClip->start() +
                                            piece->localEndTick(context->m_appModel->timeline()));
    }
    const int laterTick = waveformEnd + 480;
    QVERIFY(runtime.timeline().setTempo(commandContext(), laterTick, 180));
    QCOMPARE(runtime.documentVersion().revision, initialVersion.revision + 1);
    QCOMPARE(singingClip->pieces(), pieces);
    QTRY_VERIFY(waveformMatches(true));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    QTRY_VERIFY(waveformMatches(true));
    const auto before = runtime.documentVersion();
    const auto *undoEntry = historyManager->nextUndoEntry();
    phonemes.setTimeRange(laterTick, laterTick + 1920);
    QTRY_VERIFY(waveformMatches(false));
    phonemes.setTimeRange(0, 1920);
    QTRY_VERIFY(waveformMatches(true));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);
    const auto completedLoads = loaded.count();
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    phonemes.setDataContext(nullptr);

    {
        TestSupport::ThreadPoolBarrier decoding;
        QTRY_VERIFY(decoding.ready());
        phonemes.setDataContext(singingClip);
        phonemes.setDataContext(nullptr);
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(loaded.count(), completedLoads);

    QTemporaryDir waveFiles;
    QVERIFY(waveFiles.isValid());
    QVector<float> transients(51203, 0.0f);
    for (int group = 0; group < 40; ++group) {
        transients[group * 1280 + 1278] = 0.75f;
        transients[group * 1280 + 1279] = -0.75f;
    }
    const auto transientPath = waveFiles.filePath(QStringLiteral("transients.wav"));
    QVERIFY(TestSupport::writeWave(transientPath, transients));
    QStringList originalPaths;
    for (auto *piece : pieces) {
        originalPaths.append(piece->audioPath);
        piece->audioPath = transientPath;
    }
    const auto restorePaths = qScopeGuard([&] {
        phonemes.setDataContext(nullptr);
        for (qsizetype index = 0; index < pieces.size(); ++index)
            pieces.at(index)->audioPath = originalPaths.at(index);
    });
    loaded.clear();
    phonemes.setTimeRange(0, 1920);
    phonemes.setDataContext(singingClip);
    QTRY_VERIFY_WITH_TIMEOUT(std::any_of(loaded.cbegin(), loaded.cend(),
                                         [pieceId](const auto &arguments) {
                                             return arguments.first().toInt() == pieceId;
                                         }),
                             10000);
    QVERIFY(pool->waitForDone(5000));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    const auto transientWaveform = TestSupport::grabQuickItem(window, phonemes);
    QCOMPARE(transientWaveform.size(), notesOnly.size());
    const int quarter = transientWaveform.height() / 4;
    const auto hasPeaks = [&](int top) {
        const QRect band(0, top, transientWaveform.width(), quarter);
        return TestSupport::countColor(transientWaveform.copy(band), ink) >
               TestSupport::countColor(notesOnly.copy(band), ink) + quarter;
    };
    QVERIFY(hasPeaks(0));
    QVERIFY(hasPeaks(transientWaveform.height() - quarter));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!editSessionManager->hasActiveTransaction());
}
