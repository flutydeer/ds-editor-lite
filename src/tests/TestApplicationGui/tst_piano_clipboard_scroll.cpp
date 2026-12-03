#include "tst_application_gui.h"
#include "../TestSupport/QuickPianoCoordinates.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Global/ControllerGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/NoteView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollContextMenuController.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsScene.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include "UI/Views/ClipEditor/PianoRoll/PronunciationView.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QMenu>
#include <QMimeData>
#include <QScopeGuard>
#include <QTimer>
#include <QWindow>
#include <QtTest/QTest>

#include <algorithm>
#include <functional>

namespace {
    void withPianoMenu(PianoRollView &owner, PianoRollRhiWidget &canvas, const QPoint &position,
                       const std::function<void(QMenu &)> &interact) {
        bool entered = false;
        QTimer action;
        action.setSingleShot(true);
        QObject::connect(&action, &QTimer::timeout, &owner, [&] {
            const auto closeMenu = qScopeGuard([&] {
                for (auto *owned :
                     owner.findChildren<QMenu *>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (owned->isVisible())
                        owned->close();
                }
            });
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            QCOMPARE(menu->parentWidget(), &owner);
            entered = true;
            interact(*menu);
        });
        const auto global = canvas.mapToGlobal(position);
        QCursor::setPos(global);
        QTest::mouseMove(owner.windowHandle(), owner.mapFromGlobal(global));
        QContextMenuEvent event(QContextMenuEvent::Mouse, position, global);
        action.start(0);
        QApplication::sendEvent(&canvas, &event);
        action.stop();
        QVERIFY(entered);
    }

    QAction *actionNamed(QMenu &menu, const QString &text) {
        for (auto *action : menu.actions()) {
            if (action->text() == text)
                return action;
        }
        return nullptr;
    }
}

void ApplicationGuiTests::pianoContextMenuPastePreservesRelativeNotesAndManualWords() {
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.project().patchClipProperties(
        commandContext(), {.id = Automation::ClipId(singingClip->id()), .start = 4800}));
    Automation::NoteDraftDto first;
    first.localStart = 480;
    first.length = 240;
    first.keyIndex = 60;
    first.lyric = QStringLiteral("kept");
    first.language = QStringLiteral("eng");
    first.pronunciation.edited = QStringLiteral("k eh p t");
    auto second = first;
    second.localStart = 960;
    second.keyIndex = 64;
    second.lyric = QStringLiteral("word");
    second.pronunciation.edited = QStringLiteral("w er d");
    const QList<Automation::NoteDraftDto> drafts{first, second};
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        drafts));
    const auto originalNotes = singingClip->notes().toList();
    QCOMPARE(originalNotes.size(), drafts.size());
    const QList<int> originalIds{originalNotes.at(0)->id(), originalNotes.at(1)->id()};

    auto previousClipboard = std::make_unique<QMimeData>();
    if (const auto *mime = QApplication::clipboard()->mimeData()) {
        for (const auto &format : mime->formats())
            previousClipboard->setData(format, mime->data(format));
    }
    const auto restoreClipboard =
        qScopeGuard([&] { QApplication::clipboard()->setMimeData(previousClipboard.release()); });
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    view->hide();
    PianoRollView piano;
    piano.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { piano.setDataContext(nullptr); });
    piano.resize(1000, 600);
    piano.show();
    piano.activateWindow();
    QTRY_VERIFY(piano.isActiveWindow());
    QVERIFY(piano.setViewScale(1.0, 1.0));
    QVERIFY(piano.centerAt(singingClip->start() + 1920, 62));
    auto *canvas = piano.findChild<PianoRollRhiWidget *>();
    QVERIFY(canvas);
    canvas->setHorizontalBarValue(0);
    piano.onEditModeChanged(ClipEditorGlobal::Select);
    QTRY_VERIFY(canvas->isVisible() && canvas->width() > 800);
    const auto pointAt = [&](int tick, double key) {
        return TestSupport::pianoPoint(*canvas, singingClip->start() + tick, key);
    };
    const auto sourcePosition = pointAt(600, 60);
    const auto secondPosition = pointAt(1080, 64);
    const auto destinationPosition = pointAt(2180, 58);
    for (const auto &point : {sourcePosition, secondPosition, destinationPosition})
        QVERIFY(canvas->rect().contains(point));
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, sourcePosition);
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, secondPosition);
    QCOMPARE(appStatus->selectedNotes.get(), originalIds);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    withPianoMenu(piano, *canvas, sourcePosition, [&](QMenu &menu) {
        auto *copy = actionNamed(menu, PianoRollContextMenuController::tr("&Copy"));
        QVERIFY(copy);
        QVERIFY(copy->isEnabled());
        QTest::mouseClick(&menu, Qt::LeftButton, Qt::NoModifier,
                          menu.actionGeometry(copy).center());
    });
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(
        ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams)));
    const QList<int> previewStarts{2160, 2640};
    const auto noteAndPronunciationImages = [&] {
        const auto frame = canvas->grabFramebuffer();
        const auto dpr = canvas->devicePixelRatioF();
        QList<QImage> images;
        for (qsizetype i = 0; i < drafts.size(); ++i) {
            const auto key = drafts[i].keyIndex;
            const QRect note(pointAt(previewStarts[i], key + 0.5),
                             pointAt(previewStarts[i] + drafts[i].length, key - 0.5));
            const QRect label(note.left(), note.bottom() + 2, note.width(), 14);
            for (const auto &region : {note.adjusted(2, 2, -2, -2), label}) {
                const QRect pixels(region.topLeft() * dpr, region.size() * dpr);
                images.append(frame.copy(pixels));
            }
        }
        return images;
    };
    const auto emptyRegions = noteAndPronunciationImages();
    QVERIFY(std::none_of(emptyRegions.cbegin(), emptyRegions.cend(),
                         [](const QImage &image) { return image.isNull(); }));
    QList<QImage> previewRegions;
    const auto previewAndFinish = [&](bool commit) {
        withPianoMenu(piano, *canvas, destinationPosition, [&](QMenu &menu) {
            auto *paste = actionNamed(menu, PianoRollContextMenuController::tr("&Paste"));
            QVERIFY(paste);
            QVERIFY(paste->isEnabled());
            const auto position = menu.actionGeometry(paste).center();
            QVERIFY(menu.windowHandle());
            QTest::mouseMove(menu.windowHandle(), position);
            QTRY_COMPARE(menu.activeAction(), paste);
            const auto previewIsVisible = [&] {
                previewRegions = noteAndPronunciationImages();
                for (qsizetype i = 0; i < previewRegions.size(); ++i) {
                    if (previewRegions[i] == emptyRegions[i])
                        return false;
                }
                return true;
            };
            QTRY_VERIFY(previewIsVisible());
            QCOMPARE(singingClip->notes().count(), originalNotes.size());
            QCOMPARE(runtime.documentVersion(), before);
            QVERIFY(!historyManager->canUndo());
            if (commit)
                QTest::mouseClick(&menu, Qt::LeftButton, Qt::NoModifier, position);
            else
                QTest::keyClick(&menu, Qt::Key_Escape);
        });
    };
    previewAndFinish(false);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(noteAndPronunciationImages(), emptyRegions);
    QCOMPARE(singingClip->notes().count(), originalNotes.size());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    previewAndFinish(true);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(noteAndPronunciationImages() != previewRegions);
    QList<Note *> pasted;
    for (auto *note : singingClip->notes()) {
        if (!originalIds.contains(note->id()))
            pasted.append(note);
    }
    QCOMPARE(pasted.size(), drafts.size());
    for (qsizetype index = 0; index < pasted.size(); ++index) {
        const auto *note = pasted.at(index);
        const auto &source = drafts.at(index);
        QCOMPARE(note->localStart(), previewStarts.at(index));
        QCOMPARE(note->length(), source.length);
        QCOMPARE(note->keyIndex(), source.keyIndex);
        QCOMPARE(note->lyric(), source.lyric);
        QCOMPARE(note->pronunciation().edited, source.pronunciation.edited);
        const auto middle = pointAt(note->localStart() + note->length() / 2, note->keyIndex());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, middle);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{note->id()});
    }
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(singingClip->notes().toList(), originalNotes);
    QTRY_COMPARE(noteAndPronunciationImages(), emptyRegions);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pronunciationMenuChangesOnlyTheClickedNote_data() {
    QTest::addColumn<bool>("pressMouseButton");
    QTest::newRow("right-mouse-selection") << true;
    QTest::newRow("context-event-selection") << false;
}

void ApplicationGuiTests::pronunciationMenuChangesOnlyTheClickedNote() {
    QFETCH(bool, pressMouseButton);
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    Automation::NoteDraftDto first;
    first.localStart = 480;
    first.length = 480;
    first.keyIndex = 60;
    first.lyric = QStringLiteral("word");
    first.language = QStringLiteral("eng");
    first.pronunciation.edited = QStringLiteral("w er d");
    first.pronunciationCandidates = {QStringLiteral("w er d"), QStringLiteral("w ao d")};
    auto second = first;
    second.localStart = 1200;
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {first, second}));
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 2);
    const auto untouched = notes.last()->serialize();
    view->hide();
    PianoRollView piano;
    piano.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { piano.setDataContext(nullptr); });
    piano.resize(1000, 600);
    piano.show();
    piano.activateWindow();
    QVERIFY(piano.setViewScale(1.0, 1.0));
    QVERIFY(piano.centerAt(1920, 60));
    auto *canvas = piano.findChild<PianoRollRhiWidget *>();
    QVERIFY(canvas);
    QTRY_VERIFY(canvas->isVisible());
    const auto *note = notes.first();
    const auto position = TestSupport::pianoPoint(
                              *canvas, singingClip->start() + note->localStart() + note->length() / 2,
                              note->keyIndex() - 0.5) + QPoint(0, 7);
    QVERIFY(canvas->rect().contains(position));
    appStatus->selectedNotes = QList<int>{notes.last()->id()};
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeContents = TestSupport::projectSnapshot(*context->m_appModel);
    if (pressMouseButton) {
        QTest::mouseClick(canvas, Qt::RightButton, Qt::NoModifier, position);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{notes.first()->id()});
    } else {
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{notes.last()->id()});
    }
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QVERIFY(!historyManager->canUndo());
    withPianoMenu(piano, *canvas, position, [&](QMenu &menu) {
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{notes.first()->id()});
        auto *current = actionNamed(menu, first.pronunciation.edited);
        auto *alternative = actionNamed(menu, first.pronunciationCandidates.last());
        QVERIFY(current);
        QVERIFY(alternative);
        QVERIFY(current->isChecked());
        QVERIFY(!alternative->isChecked());
        QTest::mouseClick(&menu, Qt::LeftButton, Qt::NoModifier,
                          menu.actionGeometry(alternative).center());
    });
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(notes.first()->pronunciation().edited, first.pronunciationCandidates.last());
    QCOMPARE(notes.first()->lyric(), first.lyric);
    QCOMPARE(notes.last()->serialize(), untouched);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(notes.first()->pronunciation().edited, first.pronunciation.edited);
    QCOMPARE(notes.last()->serialize(), untouched);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoNoteDragContinuesDuringEdgeScrollingAndStopsOnFinish_data() {
    QTest::addColumn<bool>("vertical");
    QTest::newRow("horizontal") << false;
    QTest::newRow("vertical") << true;
}

void ApplicationGuiTests::pianoNoteDragContinuesDuringEdgeScrollingAndStopsOnFinish() {
    QFETCH(bool, vertical);
    createPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    Automation::NoteDraftDto draft;
    draft.localStart = 480;
    draft.length = 240;
    draft.keyIndex = 60;
    draft.lyric = QStringLiteral("la");
    draft.language = QStringLiteral("eng");
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {draft}));
    const auto *note = *singingClip->notes().begin();
    const auto noteId = note->id();
    view->setEditMode(ClipEditorGlobal::Select);
    QVERIFY(view->setViewportScale(3.0, 1.0));
    view->activateWindow();
    QTRY_VERIFY(view->isActiveWindow());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto previousCursor = QCursor::pos();
    QPoint releasePosition;
    bool pressed = false;
    const auto releaseInput = qScopeGuard([&] {
        if (pressed) {
            QTest::keyClick(view.get(), Qt::Key_Escape);
            QTest::mouseRelease(view->windowHandle(), Qt::LeftButton, Qt::NoModifier,
                                view->viewport()->mapTo(view.get(), releasePosition));
        }
        QCursor::setPos(previousCursor);
    });
    const auto dragToEdge = [&](bool commit) {
        view->setViewportCenterAt(1920, draft.keyIndex, false);
        view->setViewportStartTick(0);
        QCoreApplication::processEvents();
        const auto press = pointFor(draft.localStart + draft.length / 2, draft.keyIndex);
        releasePosition = vertical ? QPoint(press.x(), view->viewport()->rect().bottom() - 1)
                                   : QPoint(view->viewport()->rect().right() - 1, press.y());
        QVERIFY(view->viewport()->rect().contains(press));
        QVERIFY(view->viewport()->rect().contains(releasePosition));
        const auto windowPoint = [&](const QPoint &point) {
            return view->viewport()->mapTo(view.get(), point);
        };
        QCursor::setPos(view->viewport()->mapToGlobal(press));
        QTest::mouseMove(view->windowHandle(), windowPoint(press));
        QTest::mousePress(view->windowHandle(), Qt::LeftButton, Qt::NoModifier, windowPoint(press));
        pressed = true;
        QVERIFY(QGuiApplication::mouseButtons().testFlag(Qt::LeftButton));
        QCursor::setPos(view->viewport()->mapToGlobal(releasePosition));
        QTest::mouseMove(view->windowHandle(), windowPoint(releasePosition));
        QCOMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
        const auto firstPreview = appStatus->pianoRollNoteEditPreview.get().first();
        const auto firstVisibleTick = view->startTick();
        const auto scrollPosition = [&] {
            return vertical ? view->verticalBarValue() : view->horizontalBarValue();
        };
        const auto firstScrollPosition = scrollPosition();
        // No further move event is sent: the real scroll timer must continue the same drag.
        QTRY_VERIFY(scrollPosition() > firstScrollPosition &&
                    appStatus->pianoRollNoteEditPreview.get().size() == 1 &&
                    (vertical ? appStatus->pianoRollNoteEditPreview.get().first().keyIndex <
                                    firstPreview.keyIndex
                              : appStatus->pianoRollNoteEditPreview.get().first().rStart >
                                    firstPreview.rStart));
        const auto lastPreview = appStatus->pianoRollNoteEditPreview.get().first();
        QCOMPARE(lastPreview.id, noteId);
        QCOMPARE(lastPreview.length, draft.length);
        if (vertical)
            QCOMPARE(lastPreview.rStart, draft.localStart);
        else {
            QVERIFY(view->startTick() > firstVisibleTick);
            QCOMPARE(lastPreview.keyIndex, draft.keyIndex);
        }
        QCOMPARE(note->localStart(), draft.localStart);
        QCOMPARE(note->keyIndex(), draft.keyIndex);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(editSessionManager->hasActiveTransaction());
        if (!commit)
            QTest::keyClick(view.get(), Qt::Key_Escape);
        QTest::mouseRelease(view->windowHandle(), Qt::LeftButton, Qt::NoModifier,
                            windowPoint(releasePosition));
        pressed = false;
        QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
        QVERIFY(!editSessionManager->hasActiveTransaction());
        if (commit) {
            if (vertical) {
                QVERIFY(note->keyIndex() <= lastPreview.keyIndex);
                QCOMPARE(note->localStart(), draft.localStart);
            } else {
                QVERIFY(note->localStart() >= lastPreview.rStart);
                QCOMPARE(note->keyIndex(), draft.keyIndex);
            }
        } else {
            QCOMPARE(note->localStart(), draft.localStart);
            QCOMPARE(note->keyIndex(), draft.keyIndex);
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        }
        QCOMPARE(note->length(), draft.length);
        const auto stoppedAt = scrollPosition();
        QTest::qWait(100);
        QCOMPARE(scrollPosition(), stoppedAt);
        QCOMPARE(runtime.documentVersion().revision, before.revision + (commit ? 1 : 0));
    };
    dragToEdge(false);
    if (QTest::currentTestFailed())
        return;
    dragToEdge(true);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(historyManager->canUndo());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(note->localStart(), draft.localStart);
    QCOMPARE(note->keyIndex(), draft.keyIndex);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(sceneNote(noteId));
    QCOMPARE(sceneNote(noteId)->rStart(), draft.localStart);
    QCOMPARE(sceneNote(noteId)->keyIndex(), draft.keyIndex);
    QVERIFY(!historyManager->canUndo());
}
