#include "tst_application_gui.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/EditorContextMenus.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Global/ControllerGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollContextMenuController.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QMimeData>
#include <QScopeGuard>
#include <QWindow>
#include <QtTest/QTest>

#include <algorithm>
#include <functional>

namespace {
    void withPianoMenu(PianoRollCanvasItem &canvas, const QPoint &position,
                       const std::function<void(QQuickItem &)> &interact) {
        QCursor::setPos(canvas.mapToGlobal(position).toPoint());
        QTest::mouseMove(canvas.window(), canvas.mapToScene(position).toPoint());
        TestSupport::requestPianoMenu(canvas, position);
        const auto closeMenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        QCOMPARE(TestSupport::editorContextOwner(*menu), canvas.window());
        interact(*menu);
        QTRY_VERIFY(!TestSupport::editorContextMenu());
    }
}

void ApplicationGuiTests::pianoNoteDragContinuesDuringVerticalEdgeScrolling() {
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto id = insertSelectedNote();
    QVERIFY(id >= 0);
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    const auto drag = [&](bool commit) {
        QVERIFY(canvas.centerAt(1920, 62));
        const auto press = pointFor(600, 62);
        QPoint edge = canvas.mapFromScene(press).toPoint();
        edge.setY(qFloor(canvas.height()) - 2);
        edge = canvas.mapToScene(edge).toPoint();
        QCursor::setPos(window.mapToGlobal(press));
        QTest::mouseMove(&window, press);
        QTest::mousePress(&window, Qt::LeftButton, {}, press);
        bool pressed = true;
        const auto releaseOnFailure = qScopeGuard([&] {
            if (pressed) {
                QTest::keyClick(&window, Qt::Key_Escape);
                QTest::mouseRelease(&window, Qt::LeftButton, {}, edge);
            }
        });
        QCursor::setPos(window.mapToGlobal(edge));
        QTest::mouseMove(&window, edge);
        QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
        const auto firstKey = appStatus->pianoRollNoteEditPreview.get().first().keyIndex;
        const auto firstOffset = canvas.scrollOffset().y();
        QTRY_VERIFY(canvas.scrollOffset().y() > firstOffset &&
                    appStatus->pianoRollNoteEditPreview.get().size() == 1 &&
                    appStatus->pianoRollNoteEditPreview.get().first().keyIndex < firstKey);
        const auto lastKey = appStatus->pianoRollNoteEditPreview.get().first().keyIndex;
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
        if (!commit)
            QTest::keyClick(&window, Qt::Key_Escape);
        QTest::mouseRelease(&window, Qt::LeftButton, {}, edge);
        pressed = false;
        QTRY_VERIFY(!editSessionManager->hasActiveTransaction());
        QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
        const auto *note = singingClip->findNoteById(id);
        QVERIFY(note);
        QCOMPARE(note->localStart(), 480);
        if (commit)
            QVERIFY(note->keyIndex() <= lastKey);
        else
            QCOMPARE(note->keyIndex(), 62);
        const auto stopped = canvas.scrollOffset();
        QVERIFY(!QTest::qWaitFor([&] { return canvas.scrollOffset() != stopped; }, 100));
        QCOMPARE(runtime.documentVersion().revision, before.revision + (commit ? 1 : 0));
    };
    drag(false);
    if (QTest::currentTestFailed())
        return;
    drag(true);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoContextMenuPastePreservesRelativeNotesAndManualWords() {
    createPianoRollProject();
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
    TestSupport::PianoRollWindow pianoWindow;
    auto &piano = pianoWindow.view();
    piano.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { piano.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(pianoWindow, {1000, 600});
    QTRY_VERIFY(pianoWindow.isActive());
    QVERIFY(piano.setViewScale(1.0, 1.0));
    QVERIFY(piano.centerAt(singingClip->start() + 1920, 62));
    auto *canvas = piano.findChild<PianoRollCanvasItem *>();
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
        QVERIFY(canvas->contains(point));
    TestSupport::pianoMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, sourcePosition);
    TestSupport::pianoMouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, secondPosition);
    QCOMPARE(appStatus->selectedNotes.get(), originalIds);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    withPianoMenu(*canvas, sourcePosition, [&](QQuickItem &menu) {
        auto *copy = TestSupport::editorContextAction(menu, PianoRollContextMenuController::tr("&Copy"));
        QVERIFY(copy);
        TestSupport::clickEditorContextAction(copy);
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(QApplication::clipboard()->mimeData()->hasFormat(
        ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams)));
    const QList<int> previewStarts{2160, 2640};
    const auto noteAndPronunciationImages = [&] {
        const auto frame = TestSupport::grabQuickItem(pianoWindow, *canvas);
        const auto dpr = pianoWindow.effectiveDevicePixelRatio();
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
        withPianoMenu(*canvas, destinationPosition, [&](QQuickItem &menu) {
            auto *paste = TestSupport::editorContextAction(menu, PianoRollContextMenuController::tr("&Paste"));
            QVERIFY(paste);
            QVERIFY(paste->isEnabled());
            QVERIFY(menu.window());
            QTest::mouseMove(menu.window(), TestSupport::quickCenter(paste));
            QTRY_VERIFY(paste->property("highlighted").toBool());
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
                TestSupport::clickEditorContextAction(paste);
            else
                QTest::keyClick(menu.window(), Qt::Key_Escape);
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
        TestSupport::pianoMouseClick(canvas, Qt::LeftButton, {}, middle);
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
    createPianoRollProject();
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
    TestSupport::PianoRollWindow pianoWindow;
    auto &piano = pianoWindow.view();
    piano.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { piano.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(pianoWindow, {1000, 600});
    QVERIFY(piano.setViewScale(1.0, 1.0));
    QVERIFY(piano.centerAt(1920, 60));
    auto *canvas = piano.findChild<PianoRollCanvasItem *>();
    QVERIFY(canvas);
    QTRY_VERIFY(canvas->isVisible());
    const auto *note = notes.first();
    const auto position = TestSupport::pianoPoint(
                              *canvas, singingClip->start() + note->localStart() + note->length() / 2,
                              note->keyIndex() - 0.5) + QPoint(0, 7);
    QVERIFY(canvas->contains(position));
    appStatus->selectedNotes = QList<int>{notes.last()->id()};
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeContents = TestSupport::projectSnapshot(*context->m_appModel);
    if (pressMouseButton) {
        TestSupport::pianoMouseClick(canvas, Qt::RightButton, Qt::NoModifier, position);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{notes.first()->id()});
    } else {
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{notes.last()->id()});
    }
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QVERIFY(!historyManager->canUndo());
    withPianoMenu(*canvas, position, [&](QQuickItem &menu) {
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{notes.first()->id()});
        auto *current = TestSupport::editorContextAction(menu, first.pronunciation.edited);
        auto *alternative = TestSupport::editorContextAction(menu, first.pronunciationCandidates.last());
        QVERIFY(current);
        QVERIFY(alternative);
        QVERIFY(current->property("checked").toBool());
        QVERIFY(!alternative->property("checked").toBool());
        TestSupport::clickEditorContextAction(alternative);
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(notes.first()->pronunciation().edited, first.pronunciationCandidates.last());
    QCOMPARE(notes.first()->lyric(), first.lyric);
    QCOMPARE(notes.last()->serialize(), untouched);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(notes.first()->pronunciation().edited, first.pronunciation.edited);
    QCOMPARE(notes.last()->serialize(), untouched);
    QVERIFY(!historyManager->canUndo());
}
