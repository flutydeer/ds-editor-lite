#include "tst_application_gui.h"
#include "../TestSupport/PointerEvents.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/QuickPianoCoordinates.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/Common/EditorTouchGesture.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QtTest/QTest>

namespace {
    void cancelTouch(QWindow &window, const QPointingDevice *device) {
        QTouchEvent cancel(QEvent::TouchCancel, device);
        QCoreApplication::sendEvent(&window, &cancel);
    }

    void deactivate(QWindow &window) {
        QEvent event(QEvent::WindowDeactivate);
        QCoreApplication::sendEvent(&window, &event);
    }

    void leaveTabletProximity(QWindow &window, const QPointingDevice &pen, QPoint position) {
        QTabletEvent event(QEvent::TabletLeaveProximity, &pen, position,
                           window.mapToGlobal(position), 0, 0, 0, 0, 0, 0, Qt::NoModifier,
                           Qt::NoButton, Qt::NoButton);
        QCoreApplication::sendEvent(qApp, &event);
    }

    QWindow *textMenuWindow(QQuickWindow &owner) {
        for (auto *popup : QGuiApplication::topLevelWindows())
            if (popup->isVisible() && popup->type() == Qt::Popup &&
                owner.isAncestorOf(popup, QWindow::IncludeTransients))
                return popup;
        return &owner;
    }
}

void ApplicationGuiTests::pianoTouchInlineLyricsKeepsEditingAndRecovers_data() {
    QTest::addColumn<QString>("finish");
    QTest::newRow("drag-cancel") << QStringLiteral("cancel");
    QTest::newRow("submit-before-lift") << QStringLiteral("submit");
    QTest::newRow("text-menu-on-lift") << QStringLiteral("menu");
}

void ApplicationGuiTests::pianoTouchInlineLyricsKeepsEditingAndRecovers() {
    QFETCH(QString, finish);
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
    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(&window, device, false);
    const auto cleanup = qScopeGuard([&] { cancelTouch(window, device); });
    const auto point = pointFor(600, 62);
    for (int tap = 0; tap < 2; ++tap) {
        touch.press(0, point).commit(false);
        touch.release(0, point).commit(false);
    }
    QQuickItem *input = nullptr;
    QTRY_VERIFY((input = canvas.findChild<QQuickItem *>("inlineEditTextField")) &&
                input->hasActiveFocus());
    const auto setText = [&](const QString &text) {
        QTest::keySequence(&window, QKeySequence::SelectAll);
        QApplication::clipboard()->setText(text);
        QTest::keySequence(&window, QKeySequence::Paste);
        QCOMPARE(input->property("text").toString(), text);
    };
    setText(QStringLiteral("draft"));
    if (QTest::currentTestFailed())
        return;
    const auto left = input->mapToScene({3, input->height() / 2}).toPoint();
    const auto right = input->mapToScene({input->width() - 4, input->height() / 2}).toPoint();
    const auto viewport = canvas.viewState();
    touch.press(0, right).commit();
    if (finish == QStringLiteral("menu")) {
        QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 50);
        QVERIFY(!input->property("menuVisible").toBool());
        touch.release(0, right).commit();
        QTRY_VERIFY(input->property("menuVisible").toBool());
        QTest::keyClick(textMenuWindow(window), Qt::Key_Escape);
        QTRY_VERIFY(!input->property("menuVisible").toBool() && input->hasActiveFocus());
    } else if (finish == QStringLiteral("cancel")) {
        touch.move(0, left).commit();
        QTRY_VERIFY(!input->property("selectedText").toString().isEmpty());
        cancelTouch(window, device);
        touch.release(0, left).commit();
        QTRY_VERIFY(input->hasActiveFocus());
    }
    QCOMPARE(canvas.viewState(), viewport);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QCOMPARE(runtime.documentVersion(), before);
    setText(QStringLiteral("finger lyric"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(&window, Qt::Key_Return);
    QTRY_VERIFY(!input->isVisible());
    QCOMPARE(singingClip->findNoteById(id)->lyric(), QStringLiteral("finger lyric"));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    if (finish == QStringLiteral("submit"))
        touch.release(0, right).commit();

    canvas.setEditMode(ClipEditorGlobal::DrawNote);
    const auto from = pointFor(1530, 66);
    const auto to = pointFor(1890, 66);
    touch.press(0, from).commit();
    touch.move(0, to).commit();
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    touch.release(0, to).commit();
    QTRY_COMPARE(singingClip->notes().count(), 2);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);
    QVERIFY(runtime.history().undo(commandContext()));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoPenClickOwnsOnlyItsContextMenu() {
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    const auto id = insertSelectedNote();
    QVERIFY(id >= 0);
    auto &runtime = *context->m_coreRuntime;
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto position = pointFor(600, 62);
    const QPointingDevice pen(
        QStringLiteral("Fixture barrel pen"), 1002, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const auto cleanup = qScopeGuard(TestSupport::dismissEditorContextMenu);
    QSignalSpy menus(&canvas, &PianoRollCanvasItem::contextMenuRequested);
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletPress, position, 0.7,
                                 Qt::RightButton, Qt::RightButton);
    QVERIFY(menus.isEmpty());
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletRelease, position, 0,
                                 Qt::RightButton, Qt::NoButton);
    QTRY_COMPARE(menus.size(), 1);
    QTRY_VERIFY(TestSupport::editorContextMenu());
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{id});
    QContextMenuEvent platformCopy(QContextMenuEvent::Mouse, position,
                                   window.mapToGlobal(position));
    QCoreApplication::sendEvent(&window, &platformCopy);
    QCOMPARE(menus.size(), 1);
    TestSupport::dismissEditorContextMenu();
    QTRY_VERIFY(!TestSupport::editorContextMenu());
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QContextMenuEvent keyboardMenu(QContextMenuEvent::Keyboard, position,
                                   window.mapToGlobal(position));
    QCoreApplication::sendEvent(&window, &keyboardMenu);
    QTRY_COMPARE(menus.size(), 2);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoTouchpadContactsDoNotEditOrNavigate_data() {
    QTest::addColumn<bool>("move");
    QTest::newRow("drag-on-selected-note") << true;
    QTest::newRow("hold-on-unselected-note") << false;
}

void ApplicationGuiTests::pianoTouchpadContactsDoNotEditOrNavigate() {
    QFETCH(bool, move);
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    const auto id = insertSelectedNote();
    QVERIFY(id >= 0);
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    const QList<int> selection = move ? QList<int>{id} : QList<int>{};
    appStatus->selectedNotes = selection;
    historyManager->reset();
    const auto before = context->m_coreRuntime->documentVersion();
    const auto viewport = canvas.viewState();
    const auto position = pointFor(600, 62);
    auto *device = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad,
                                          QInputDevice::Capability::Position |
                                              QInputDevice::Capability::MouseEmulation);
    auto touch = QTest::touchEvent(&window, device, false);
    const auto cleanup = qScopeGuard([&] {
        cancelTouch(window, device);
        TestSupport::dismissEditorContextMenu();
    });
    QSignalSpy menus(&canvas, &PianoRollCanvasItem::contextMenuRequested);
    touch.press(0, position).commit();
    if (move) {
        const auto end = position + QPoint(60, -40);
        touch.move(0, end).commit();
        touch.release(0, end).commit();
    } else {
        QTest::qWait(EditorTouchGesture::Config{}.longPressMs + 50);
        touch.release(0, position).commit();
    }
    QVERIFY(menus.isEmpty());
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QCOMPARE(appStatus->selectedNotes.get(), selection);
    QCOMPARE(canvas.viewState(), viewport);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(!historyManager->canUndo());
    QTest::mouseClick(&window, Qt::LeftButton, {}, position);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{id});
}

void ApplicationGuiTests::pianoTouchDrawingCommitsOrCancels_data() {
    QTest::addColumn<bool>("navigate");
    QTest::newRow("platform-cancel") << false;
    QTest::newRow("second-finger-navigates") << true;
}

void ApplicationGuiTests::pianoTouchDrawingCommitsOrCancels() {
    QFETCH(bool, navigate);
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    canvas.setEditMode(ClipEditorGlobal::DrawNote);
    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(&window, device, false);
    const auto cleanup = qScopeGuard([&] { cancelTouch(window, device); });
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto before = runtime.documentVersion();
    const auto from = pointFor(510, 60);
    const auto to = pointFor(990, 60);
    touch.press(0, from).commit();
    touch.move(0, to).commit();
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    auto *pad = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad);
    cancelTouch(window, pad);
    QVERIFY(editSessionManager->hasActiveTransaction());
    QCOMPARE(runtime.documentVersion(), before);
    if (navigate) {
        const auto other = to + QPoint(90, -90);
        touch.stationary(0).press(1, other).commit();
        QTRY_VERIFY(!editSessionManager->hasActiveTransaction());
        touch.move(0, to + QPoint(-20, 20)).move(1, other + QPoint(20, -20)).commit();
        QTRY_VERIFY(canvas.scaleX() > 1 && canvas.scaleY() > 1);
        touch.stationary(0).release(1, other + QPoint(20, -20)).commit();
        touch.move(0, to + QPoint(-40, 20)).commit();
        touch.release(0, to + QPoint(-40, 20)).commit();
    } else {
        cancelTouch(window, device);
        touch.release(0, to).commit();
    }
    QTRY_VERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(appStatus->pianoRollNoteEditPreview.get().isEmpty());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    canvas.interruptNavigation();
    QVERIFY(canvas.setViewScale(1, 1));
    QVERIFY(canvas.centerAt(1920, 60));
    const auto retryFrom = pointFor(510, 60);
    const auto retryTo = pointFor(990, 60);
    touch.press(0, retryFrom).commit();
    touch.move(0, retryTo).commit();
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    touch.release(0, retryTo).commit();
    QTRY_COMPARE(singingClip->notes().count(), 1);
    const auto *note = *singingClip->notes().begin();
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->length(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoTouchSelectionAndNavigationStayIndependent_data() {
    QTest::addColumn<bool>("pronunciation");
    QTest::newRow("note-body") << false;
    QTest::newRow("pronunciation-label") << true;
}

void ApplicationGuiTests::pianoTouchSelectionAndNavigationStayIndependent() {
    QFETCH(bool, pronunciation);
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto id = insertSelectedNote();
    QVERIFY(id >= 0);
    if (pronunciation)
        QVERIFY(runtime.notes().setPronunciation(
            commandContext(), Automation::ClipId(singingClip->id()), Automation::NoteId(id), false,
            QStringLiteral("h eh l ow")));
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    QVERIFY(canvas.setViewScale(2, 1));
    canvas.setHorizontalBarValue(0);
    appStatus->selectedNotes = QList<int>{};
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(&window, device, false);
    const auto cleanup = qScopeGuard([&] { cancelTouch(window, device); });
    const auto content = [&] {
        return pronunciation ? pointFor(600, 61.5) + QPoint(0, 7) : pointFor(600, 62);
    };
    const auto position = content();
    const auto panTo = position - QPoint(50, 40);
    const auto offset = canvas.scrollOffset();
    touch.press(0, position).commit();
    touch.move(0, panTo).commit();
    QTRY_VERIFY(canvas.scrollOffset().x() > offset.x() && canvas.scrollOffset().y() > offset.y());
    touch.release(0, panTo).commit();
    QVERIFY(appStatus->selectedNotes.get().isEmpty());
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    canvas.interruptNavigation();
    canvas.setScrollOffset(offset);

    const auto selected = content();
    touch.press(0, selected).commit();
    touch.release(0, selected).commit();
    QTRY_COMPARE(appStatus->selectedNotes.get(), QList<int>{id});
    const auto destination = selected + pointFor(1080, 64) - pointFor(600, 62);
    touch.press(0, selected).commit();
    touch.move(0, destination).commit();
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    // Quick sends touch-generated mouse events directly to the item being delivered to.
    const auto localDestination = canvas.mapFromScene(destination);
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent promoted(type, localDestination, destination, window.mapToGlobal(destination),
                             Qt::LeftButton,
                             type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                             Qt::NoModifier, Qt::MouseEventSynthesizedByQt, device);
        promoted.setAccepted(false);
        QCoreApplication::sendEvent(&canvas, &promoted);
        QVERIFY(promoted.isAccepted());
    }
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(editSessionManager->hasActiveTransaction());
    touch.release(0, destination).commit();
    QTRY_COMPARE(singingClip->findNoteById(id)->localStart(), 960);
    QCOMPARE(singingClip->findNoteById(id)->keyIndex(), 64);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoTouchLongPressDefersMenus_data() {
    QTest::addColumn<bool>("content");
    QTest::addColumn<bool>("drag");
    QTest::addColumn<bool>("delayedTimer");
    QTest::newRow("note-menu-on-release") << true << false << true;
    QTest::newRow("blank-menu-on-release") << false << false << false;
    QTest::newRow("blank-held-selection") << false << true << false;
}

void ApplicationGuiTests::pianoTouchLongPressDefersMenus() {
    QFETCH(bool, content);
    QFETCH(bool, drag);
    QFETCH(bool, delayedTimer);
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
    QSignalSpy menus(&canvas, &PianoRollCanvasItem::contextMenuRequested);
    auto *device = QTest::createTouchDevice();
    auto touch = QTest::touchEvent(&window, device, false);
    const auto cleanup = qScopeGuard([&] {
        cancelTouch(window, device);
        TestSupport::dismissEditorContextMenu();
    });
    const auto start = content ? pointFor(600, 62) : pointFor(360, 64);
    touch.press(0, start).commit(!delayedTimer);
    const auto hold = EditorTouchGesture::Config{}.longPressMs + 50;
    if (delayedTimer)
        QTest::qSleep(hold);
    else
        QTest::qWait(hold);
    QVERIFY(menus.isEmpty());
    const auto end = drag ? pointFor(840, 60) : start;
    if (drag)
        touch.move(0, end).commit();
    touch.release(0, end).commit();
    if (drag) {
        QTRY_COMPARE(appStatus->selectedNotes.get(), QList<int>{id});
        QVERIFY(menus.isEmpty());
    } else {
        QTRY_COMPARE(menus.size(), 1);
        QTRY_VERIFY(TestSupport::editorContextMenu());
        const auto menu = menus.first().first().value<PianoRollMenuContext>();
        QCOMPARE(menu.target, content ? PianoRollMenuContext::Target::Note
                                      : PianoRollMenuContext::Target::Background);
        if (content)
            QCOMPARE(menu.noteId, id);
    }
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(!editSessionManager->hasActiveTransaction());
}

void ApplicationGuiTests::pianoPenHoverHintsFollowTheDeliveredState() {
    if (QGuiApplication::platformName() == QStringLiteral("windows"))
        QSKIP("The Windows native backend delivers hover flags through pointer messages");
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    canvas.setEditMode(ClipEditorGlobal::DrawNote);
    const auto before = context->m_coreRuntime->documentVersion();
    const auto position = pointFor(600, 62);
    const QPointingDevice pen(
        QStringLiteral("Fixture hover pen"), 1004, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const QPointingDevice eraser(
        QStringLiteral("Fixture inverted pen"), 1005, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Eraser,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
    const auto hover = [&](const QPointingDevice &device, Qt::MouseButtons buttons) {
        TestSupport::sendTabletEvent(window, device, QEvent::TabletMove, position, 0,
                                     Qt::NoButton, buttons);
        QMouseEvent move(QEvent::MouseMove, position, window.mapToGlobal(position), Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier, &device);
        QCoreApplication::sendEvent(&window, &move);
    };
    hover(pen, Qt::NoButton);
    const auto neutral = canvas.cursor().shape();
    const auto cleanup = qScopeGuard([&] { leaveTabletProximity(window, eraser, position); });
    hover(pen, Qt::RightButton);
    QTRY_COMPARE(canvas.cursor().shape(), Qt::BitmapCursor);
    hover(pen, Qt::NoButton);
    QTRY_COMPARE(canvas.cursor().shape(), neutral);
    hover(eraser, Qt::NoButton);
    QTRY_COMPARE(canvas.cursor().shape(), Qt::BitmapCursor);
    leaveTabletProximity(window, eraser, position);
    QTest::mouseMove(&window, position + QPoint(1, 0));
    QTRY_COMPARE(canvas.cursor().shape(), neutral);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!editSessionManager->hasActiveTransaction());
}

void ApplicationGuiTests::pianoPenErasingCommitsOrInterrupts_data() {
    QTest::addColumn<bool>("barrel");
    QTest::addColumn<QString>("finish");
    QTest::newRow("barrel-drag-release") << true << QStringLiteral("release");
    QTest::newRow("barrel-drag-interruption") << true << QStringLiteral("deactivate");
    QTest::newRow("eraser-leaves-digitizer") << false << QStringLiteral("proximity");
}

void ApplicationGuiTests::pianoPenErasingCommitsOrInterrupts() {
    QFETCH(bool, barrel);
    QFETCH(QString, finish);
    if (finish == QStringLiteral("proximity") &&
        QGuiApplication::platformName() == QStringLiteral("windows"))
        QSKIP("The Windows native backend delivers proximity through pointer messages");
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto firstId = insertSelectedNote();
    QVERIFY(firstId >= 0);
    Automation::NoteDraftDto second;
    second.localStart = 960;
    second.length = 240;
    second.keyIndex = 64;
    second.lyric = QStringLiteral("world");
    second.language = QStringLiteral("eng");
    const auto inserted = runtime.notes().insertNotes(
        commandContext(), Automation::ClipId(singingClip->id()), {second});
    QVERIFY(inserted);
    const auto secondId = inserted.get().affectedObjects.first().value;
    auto &window = *pianoWindow;
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto first = pointFor(600, 62);
    const auto last = pointFor(1080, 64);
    const QPointingDevice pen(
        QStringLiteral("Fixture pen"), 1001, QInputDevice::DeviceType::Stylus,
        barrel ? QPointingDevice::PointerType::Pen : QPointingDevice::PointerType::Eraser,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const auto button = barrel ? Qt::RightButton : Qt::LeftButton;
    const auto cleanup = qScopeGuard([&] { deactivate(window); });
    if (finish == QStringLiteral("proximity"))
        TestSupport::sendTabletEvent(window, pen, QEvent::TabletMove, first, 0, Qt::NoButton,
                                     Qt::NoButton);
    const auto stroke = [&] {
        TestSupport::sendTabletEvent(window, pen, QEvent::TabletPress, first, 0.7, button, button);
        TestSupport::sendTabletEvent(window, pen, QEvent::TabletMove, first + QPoint(20, 0),
                                     0.7, Qt::NoButton, button);
        TestSupport::sendTabletEvent(window, pen, QEvent::TabletMove, last, 0.7, Qt::NoButton,
                                     button);
        QTRY_COMPARE(appStatus->pianoRollNoteErasePreview.get(), QList<int>({firstId, secondId}));
        QVERIFY(editSessionManager->hasActiveTransaction());
    };
    stroke();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QCOMPARE(runtime.documentVersion(), before);
    const auto release = [&] {
        TestSupport::sendTabletEvent(window, pen, QEvent::TabletRelease, last, 0, button,
                                     Qt::NoButton);
    };
    if (finish == QStringLiteral("deactivate")) {
        deactivate(window);
        release();
        QTRY_VERIFY(!editSessionManager->hasActiveTransaction());
        QVERIFY(appStatus->pianoRollNoteErasePreview.get().isEmpty());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
        stroke();
        if (QTest::currentTestFailed())
            return;
        release();
    } else if (finish == QStringLiteral("proximity")) {
        leaveTabletProximity(window, pen, last);
    } else {
        release();
    }
    QTRY_COMPARE(singingClip->notes().count(), 0);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::pianoPenTipKeepsDrawingWhenTheBarrelButtonChanges() {
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &window = *pianoWindow;
    auto &canvas = *pianoCanvas();
    canvas.setEditMode(ClipEditorGlobal::DrawNote);
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    QSignalSpy menus(&canvas, &PianoRollCanvasItem::contextMenuRequested);
    const QPointingDevice pen(
        QStringLiteral("Fixture drawing pen"), 1003, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const auto from = pointFor(510, 60);
    const auto to = pointFor(990, 60);
    const auto promote = [&](QEvent::Type type, QPoint position, Qt::MouseButton button,
                             Qt::MouseButtons buttons) {
        QMouseEvent event(type, position, window.mapToGlobal(position), button, buttons,
                          Qt::NoModifier, &pen);
        QCoreApplication::sendEvent(&window, &event);
    };
    const auto cleanup = qScopeGuard([&] { deactivate(window); });
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletPress, from, 0.7, Qt::LeftButton,
                                 Qt::LeftButton);
    promote(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletMove, to, 0.7, Qt::NoButton,
                                 Qt::LeftButton);
    promote(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    QTRY_COMPARE(appStatus->pianoRollNoteEditPreview.get().size(), 1);
    const auto preview = appStatus->pianoRollNoteEditPreview.get();
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletPress, to, 0.7, Qt::RightButton,
                                 Qt::LeftButton | Qt::RightButton);
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletRelease, to, 0.7, Qt::RightButton,
                                 Qt::LeftButton);
    QContextMenuEvent duplicate(QContextMenuEvent::Mouse, to, window.mapToGlobal(to));
    QCoreApplication::sendEvent(&window, &duplicate);
    QCOMPARE(appStatus->pianoRollNoteEditPreview.get(), preview);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(menus.isEmpty());
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletRelease, to, 0, Qt::LeftButton,
                                 Qt::NoButton);
    promote(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    QTRY_COMPARE(singingClip->notes().count(), 1);
    const auto *note = *singingClip->notes().begin();
    QCOMPARE(note->localStart(), 480);
    QCOMPARE(note->length(), 480);
    QCOMPARE(note->keyIndex(), 60);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
}
