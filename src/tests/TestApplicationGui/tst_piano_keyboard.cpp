#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/MidiSystem.h"
#include "Modules/Audio/utils/MidiInputNoteMonitor.h"
#include "UI/Controls/HorizontalPianoKeyboardItem.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollKeyboardItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include "UI/Views/ClipEditor/PianoRoll/PhonemeItem.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <lite/History/HistoryManager.h>
#include <TalcsMidi/MidiMessageIntegrator.h>
#include <TalcsMidi/MidiMessageListener.h>

#include <QApplication>
#include <QCursor>
#include <QMouseEvent>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QThread>
#include <QWheelEvent>
#include <QtTest/QTest>

namespace {
    QPoint framePixel(const QQuickWindow &window, const QImage &frame, QPoint logicalPosition) {
        // The software grab returns backing-store pixels, whose DPR tag can be 1.
        return {qRound(logicalPosition.x() * qreal(frame.width()) / window.width()),
                qRound(logicalPosition.y() * qreal(frame.height()) / window.height())};
    }

    QColor sampledPixel(const QQuickWindow &window, const QImage &frame, QPoint logicalPosition) {
        return frame.pixelColor(framePixel(window, frame, logicalPosition));
    }

    struct NoteEvent {
        int key;
        bool on;
        bool operator==(const NoteEvent &) const = default;
    };

    class KeyboardMidiReceipt final : public talcs::MidiMessageListener {
    public:
        explicit KeyboardMidiReceipt(talcs::MidiMessageIntegrator &integrator)
            : integrator(integrator) {
            integrator.flush();
            integrator.addFilter(this);
        }

        ~KeyboardMidiReceipt() override {
            integrator.removeFilter(this);
            integrator.flush();
        }

        QList<NoteEvent> events;

    protected:
        bool processMessage(const talcs::MidiMessage &message) override {
            // External-device callbacks can arrive on other threads during a local test.
            if (QThread::currentThread() == inputThread && message.isNoteOnOrOff())
                events.append({message.getNoteNumber(), message.isNoteOn()});
            return false;
        }

    private:
        talcs::MidiMessageIntegrator &integrator;
        QThread *const inputThread = QThread::currentThread();
    };
}

void ApplicationGuiTests::pianoKeyboardGlissandoAndHideReleasePressedNotes() {
    auto *integrator = AudioSystem::midiSystem()->integrator();
    QVERIFY(integrator);
    KeyboardMidiReceipt receipt(*integrator);
    const auto originalCursor = QCursor::pos();
    QQuickWindow window;
    PianoRollKeyboardItem keyboard(window.contentItem());
    const auto cleanup = qScopeGuard([&] {
        window.hide();
        QTest::mouseRelease(&window, Qt::LeftButton);
        QCursor::setPos(originalCursor);
    });
    keyboard.setKeyRange(72, 60);
    const QSize size(qRound(keyboard.implicitWidth()), 240);
    keyboard.setSize(size);
    TestSupport::showQuickEditorWindow(window, size);
    QTRY_VERIFY(keyboard.isVisible());
    const QPoint whiteC(qRound(keyboard.width() * 0.85), 230);
    const QPoint blackCSharp(qRound(keyboard.width() * 0.3), 230);
    const QPoint whiteD(whiteC.x(), 210);
    const auto before = context->m_coreRuntime->documentVersion();
    QEvent baselineLeave(QEvent::Leave);
    QApplication::sendEvent(&window, &baselineLeave);
    const auto idleKeys = window.grabWindow();
    QVERIFY(!idleKeys.isNull());
    QTest::mouseMove(&window, whiteC);
    const auto whiteHover = sampledPixel(window, window.grabWindow(), whiteC);
    QVERIFY(whiteHover != sampledPixel(window, idleKeys, whiteC));
    QVERIFY(receipt.events.isEmpty());
    QTest::mouseMove(&window, blackCSharp);
    const auto blackHover = sampledPixel(window, window.grabWindow(), blackCSharp);
    QVERIFY(blackHover != sampledPixel(window, idleKeys, blackCSharp));
    QCOMPARE(sampledPixel(window, window.grabWindow(), whiteC),
             sampledPixel(window, idleKeys, whiteC));
    QVERIFY(receipt.events.isEmpty());
    QApplication::sendEvent(&window, &baselineLeave);
    QCOMPARE(window.grabWindow(), idleKeys);
    QCursor::setPos(window.mapToGlobal(whiteC));
    QCoreApplication::processEvents();
    const auto moveTo = [&](const QPoint &position) {
        QMouseEvent move(QEvent::MouseMove, QPointF(position),
                         QPointF(window.mapToGlobal(position)), Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QApplication::sendEvent(&window, &move);
    };
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, whiteC);
    QCOMPARE(receipt.events, (QList<NoteEvent>{
                                 {60, true}
    }));
    const auto whitePressed = sampledPixel(window, window.grabWindow(), whiteC);
    QVERIFY(whitePressed != sampledPixel(window, idleKeys, whiteC));
    QVERIFY(whitePressed != whiteHover);
    moveTo(blackCSharp);
    const QList<NoteEvent> crossedBlackKey{
        {60, true },
        {60, false},
        {61, true }
    };
    QCOMPARE(receipt.events, crossedBlackKey);
    const auto blackPressed = sampledPixel(window, window.grabWindow(), blackCSharp);
    QVERIFY(blackPressed != sampledPixel(window, idleKeys, blackCSharp));
    QVERIFY(blackPressed != blackHover);
    moveTo(blackCSharp + QPoint(1, 0));
    QCOMPARE(receipt.events, crossedBlackKey);
    moveTo(whiteD);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, whiteD);
    const QList<NoteEvent> releasedGlissando{
        {60, true },
        {60, false},
        {61, true },
        {61, false},
        {62, true },
        {62, false}
    };
    QCOMPARE(receipt.events, releasedGlissando);

    receipt.events.clear();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, blackCSharp);
    QCOMPARE(receipt.events, (QList<NoteEvent>{
                                 {61, true}
    }));
    window.hide();
    const QList<NoteEvent> hiddenWhilePressed{
        {61, true },
        {61, false}
    };
    QCOMPARE(receipt.events, hiddenWhilePressed);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, blackCSharp);
    QCoreApplication::processEvents();
    QCOMPARE(receipt.events, hiddenWhilePressed);
    TestSupport::showQuickEditorWindow(window, size);
    QTRY_VERIFY(keyboard.isVisible());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, whiteC);
    const QList<NoteEvent> playedAfterReopening{
        {61, true },
        {61, false},
        {60, true },
        {60, false}
    };
    QCOMPARE(receipt.events, playedAfterReopening);
    receipt.events.clear();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, blackCSharp);
    keyboard.setVisible(false);
    QCOMPARE(receipt.events, hiddenWhilePressed);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, blackCSharp);
    QCOMPARE(receipt.events, hiddenWhilePressed);
    keyboard.setVisible(true);

    receipt.events.clear();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, whiteC);
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(&window, &leave);
    const QList<NoteEvent> releasedOnLeave{
        {60, true },
        {60, false}
    };
    QCOMPARE(receipt.events, releasedOnLeave);
    QCOMPARE(window.grabWindow(), idleKeys);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, whiteC);
    QCOMPARE(receipt.events, releasedOnLeave);

    QPoint forwardedDelta;
    connect(&keyboard, &PianoKeyboardItem::wheelScroll, &keyboard, [&](QWheelEvent *event) {
        forwardedDelta = event->angleDelta();
        event->accept();
    });
    QWheelEvent wheel(QPointF(whiteC), QPointF(window.mapToGlobal(whiteC)), {}, {0, 120},
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&window, &wheel);
    QCOMPARE(forwardedDelta, QPoint(0, 120));
    QVERIFY(wheel.isAccepted());
    QCOMPARE(receipt.events, releasedOnLeave);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::noteEditingPreviewsTheDrawnAndMovedPitch() {
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    KeyboardMidiReceipt receipt(*AudioSystem::midiSystem()->integrator());
    auto &window = *pianoWindow;
    pianoCanvas()->setEditMode(ClipEditorGlobal::DrawNote);
    QTest::mousePress(&window, Qt::LeftButton, {}, pointFor(510, 60));
    QCOMPARE(receipt.events, (QList<NoteEvent>{{60, true}}));
    // Drawing changes the length only, even when the pointer leaves the row.
    QTest::mouseMove(&window, pointFor(990, 59));
    QCOMPARE(receipt.events, (QList<NoteEvent>{{60, true}}));
    QTest::mouseRelease(&window, Qt::LeftButton, {}, pointFor(990, 59));
    QCOMPARE(receipt.events, (QList<NoteEvent>{{60, true}, {60, false}}));
    QCOMPARE(singingClip->notes().count(), 1);
    const int drawnId = (*singingClip->notes().begin())->id();

    // The selection can move up only one semitone. Audition the pressed note
    // at its projected pitch, not the other note or the row under the pointer.
    Automation::NoteDraftDto high;
    high.localStart = 1440;
    high.length = 240;
    high.keyIndex = 126;
    high.lyric = QStringLiteral("la");
    high.language = QStringLiteral("eng");
    const auto inserted = context->m_coreRuntime->notes().insertNotes(
        commandContext(), Automation::ClipId(singingClip->id()), {high});
    QVERIFY(inserted && !inserted.get().affectedObjects.isEmpty());
    appStatus->selectedNotes = QList<int>{inserted.get().affectedObjects.first().value, drawnId};
    pianoCanvas()->setEditMode(ClipEditorGlobal::Select);
    receipt.events.clear();
    QTest::mousePress(&window, Qt::LeftButton, {}, pointFor(720, 60));
    QCOMPARE(receipt.events, (QList<NoteEvent>{{60, true}}));
    QTest::mouseMove(&window, pointFor(960, 60));
    QTest::mouseMove(&window, pointFor(960, 63));
    QTest::mouseMove(&window, pointFor(960, 64));
    QCOMPARE(receipt.events, (QList<NoteEvent>{{60, true}, {60, false}, {61, true}}));
    receipt.events.clear();
    QTest::mouseMove(&window, pointFor(960, 58));
    QTest::mouseRelease(&window, Qt::LeftButton, {}, pointFor(960, 58));
    QCOMPARE(receipt.events, (QList<NoteEvent>{{61, false}, {58, true}, {58, false}}));
    const auto *moved = singingClip->findNoteById(drawnId);
    QVERIFY(moved);
    QCOMPARE(moved->keyIndex(), 58);
}

void ApplicationGuiTests::cancelingOrDisablingNotePreviewReleasesTheKey() {
    createPianoRollProject();
    openPianoRoll();
    if (QTest::currentTestFailed())
        return;
    auto &window = *pianoWindow;
    KeyboardMidiReceipt receipt(*AudioSystem::midiSystem()->integrator());
    pianoCanvas()->setEditMode(ClipEditorGlobal::DrawNote);
    const auto start = pointFor(510, 60);
    QTest::mousePress(&window, Qt::LeftButton, {}, start);
    QTest::keyClick(&window, Qt::Key_Escape);
    QCOMPARE(receipt.events, (QList<NoteEvent>{{60, true}, {60, false}}));
    QTest::mouseRelease(&window, Qt::LeftButton, {}, start);
    QCOMPARE(singingClip->notes().count(), 0);

    auto &settings = context->m_coreRuntime->settings();
    const auto original = settings.getSettings();
    QVERIFY(original);
    const auto restore =
        qScopeGuard([&] { QVERIFY(settings.updateGeneral({}, original.get().general)); });
    receipt.events.clear();
    QTest::mousePress(&window, Qt::LeftButton, {}, start);
    auto general = original.get().general;
    general.previewNotesWhileEditing = false;
    QVERIFY(settings.updateGeneral({}, general));
    QCOMPARE(receipt.events, (QList<NoteEvent>{{60, true}, {60, false}}));
    receipt.events.clear();
    QTest::mouseMove(&window, pointFor(990, 60));
    QTest::mouseRelease(&window, Qt::LeftButton, {}, pointFor(990, 60));
    pianoCanvas()->setEditMode(ClipEditorGlobal::Select);
    QTest::mousePress(&window, Qt::LeftButton, {}, pointFor(720, 60));
    QTest::mouseMove(&window, pointFor(720, 62));
    QTest::mouseRelease(&window, Qt::LeftButton, {}, pointFor(720, 62));
    QVERIFY(receipt.events.isEmpty());
    QCOMPARE(singingClip->notes().count(), 1);
    QCOMPARE((*singingClip->notes().begin())->keyIndex(), 62);

    auto *keyboard = window.view().findChild<PianoKeyboardItem *>();
    QVERIFY(keyboard);
    TestSupport::pianoMouseClick(keyboard, Qt::LeftButton, {},
                                 {keyboard->width() * 0.85, keyboard->height() / 2});
    QCOMPARE(receipt.events, (QList<NoteEvent>{{60, true}, {60, false}}));
}

void ApplicationGuiTests::horizontalPreviewKeyboardMapsKeysAndReleasesOnHide() {
    // C2 - C6: 29 white keys of 20px each, laid out like a real piano.
    QQuickWindow window;
    HorizontalPianoKeyboardItem keyboard(window.contentItem());
    const QSize nativeSize(qRound(keyboard.implicitWidth()), qRound(keyboard.implicitHeight()));
    QCOMPARE(nativeSize, QSize(580, 64));
    keyboard.setSize(nativeSize);
    keyboard.setHighlightColor(AppColorPalette::instance()->keyHighlight(0));
    QSignalSpy noteOn(&keyboard, &PianoKeyboardItem::noteOn);
    QSignalSpy noteOff(&keyboard, &PianoKeyboardItem::noteOff);
    window.resize(nativeSize);
    window.show();
    window.requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto cleanup = qScopeGuard([&] {
        window.hide();
        QTest::mouseRelease(&window, Qt::LeftButton);
    });

    // C4 is white key 14, D4 the next one, and C#4 the black key straddling
    // their shared boundary at x = 300.
    constexpr int keyWidth = 20;
    const auto whiteKeyCenter = [](const int whiteIndex) {
        return QPoint(whiteIndex * keyWidth + keyWidth / 2, 48);
    };
    const auto c4 = whiteKeyCenter(14);
    const auto d4 = whiteKeyCenter(15);
    const auto cSharp4 = QPoint(15 * keyWidth, 20);
    const auto d4UnderBlackKey = QPoint(15 * keyWidth, 48);

    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, c4);
    QCOMPARE(noteOn.count(), 1);
    QCOMPARE(noteOn.last().at(0).toInt(), 60);
    QCOMPARE(noteOff.count(), 1);
    QCOMPARE(noteOff.last().at(0).toInt(), 60);

    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, cSharp4);
    QCOMPARE(noteOn.count(), 2);
    QCOMPARE(noteOn.last().at(0).toInt(), 61);
    QCOMPARE(noteOff.count(), 2);
    QCOMPARE(noteOff.last().at(0).toInt(), 61);

    // Below the black key the same x belongs to the white key underneath.
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, d4UnderBlackKey);
    QCOMPARE(noteOn.last().at(0).toInt(), 62);

    noteOn.clear();
    noteOff.clear();
    const auto moveTo = [&](const QPoint &position) {
        QMouseEvent move(QEvent::MouseMove, QPointF(position),
                         window.mapToGlobal(position), Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QApplication::sendEvent(&window, &move);
    };
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, c4);
    moveTo(cSharp4);
    moveTo(d4);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, d4);
    QList<int> played;
    for (const auto &arguments : noteOn)
        played.append(arguments.at(0).toInt());
    QCOMPARE(played, (QList<int>{60, 61, 62}));
    QList<int> released;
    for (const auto &arguments : noteOff)
        released.append(arguments.at(0).toInt());
    QCOMPARE(released, (QList<int>{60, 61, 62}));

    noteOn.clear();
    noteOff.clear();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, cSharp4);
    QCOMPARE(noteOn.count(), 1);
    keyboard.setVisible(false);
    QCOMPARE(noteOff.count(), 1);
    QCOMPARE(noteOff.last().at(0).toInt(), 61);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, cSharp4);
    keyboard.setVisible(true);

    // Painting order: a white-key highlight must not bleed over the half of the
    // black key that straddles it, and black keys have square tops because the
    // bed is cut off at the item's top edge.
    const auto grab = [&] { return window.grabWindow(); };
    const auto overlap = QPoint(15 * keyWidth - 3, 10);
    const auto underBlackKey = QPoint(15 * keyWidth - 3, 48);
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(&window, &leave);
    const auto idle = grab();
    QVERIFY(!idle.isNull());
    QTest::mouseMove(&window, c4);
    const auto hovered = grab();
    QCOMPARE(sampledPixel(window, hovered, overlap), sampledPixel(window, idle, overlap));
    QVERIFY(sampledPixel(window, hovered, underBlackKey) !=
            sampledPixel(window, idle, underBlackKey));
    const auto distance = [](const QColor &lhs, const QColor &rhs) {
        return qAbs(lhs.red() - rhs.red()) + qAbs(lhs.green() - rhs.green()) +
               qAbs(lhs.blue() - rhs.blue());
    };
    // Just below the frame line and inside the old corner arc, so the probe only
    // reads as a key pixel when the top rounding is clipped away.
    const auto topCorner = sampledPixel(window, idle, QPoint(15 * keyWidth - 6, 1));
    QVERIFY2(distance(topCorner, keyboard.blackKeyColor()) <
                 distance(topCorner, keyboard.whiteKeyColor()),
             qPrintable(QStringLiteral("black key top corner is %1").arg(topCorner.name())));
    // The bed's outer frame keeps it readable against the card surface.
    const auto frameRow = framePixel(window, idle, {0, 30}).y();
    QCOMPARE(idle.pixelColor(0, frameRow), keyboard.dividerColor());
    QCOMPARE(idle.pixelColor(idle.width() - 1, frameRow), keyboard.dividerColor());

    // Keys held by an external note source paint like a press, in the same
    // z-order: the white key first, the black keys over it, and a white hold
    // must not bleed over the black key that straddles it.
    const auto idleKeys = grab();
    keyboard.setHeldKey(60, true);
    QVERIFY(keyboard.isKeyHeld(60));
    const auto heldWhite = grab();
    QVERIFY(sampledPixel(window, heldWhite, underBlackKey) !=
            sampledPixel(window, idleKeys, underBlackKey));
    QCOMPARE(sampledPixel(window, heldWhite, overlap), sampledPixel(window, idleKeys, overlap));
    keyboard.setHeldKey(61, true);
    const auto heldBoth = grab();
    QVERIFY(sampledPixel(window, heldBoth, overlap) != sampledPixel(window, idleKeys, overlap));
    keyboard.clearHeldKeys();
    QVERIFY(!keyboard.isKeyHeld(60));
    QCOMPARE(grab(), idleKeys);
    QApplication::sendEvent(&window, &leave);

    // Nothing listens for the wheel here, so it has to reach the scroll area.
    QWheelEvent wheel(QPointF(c4), window.mapToGlobal(c4), {}, {0, 120},
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&window, &wheel);
    QVERIFY(!wheel.isAccepted());
    QCOMPARE(noteOn.count(), 1);
}

void ApplicationGuiTests::midiInputNoteMonitorTracksHeldNotes() {
    talcs::MidiMessageIntegrator integrator;
    MidiInputNoteMonitor monitor;
    monitor.attachTo(&integrator);
    QSignalSpy pressed(&monitor, &MidiInputNoteMonitor::notePressed);
    QSignalSpy released(&monitor, &MidiInputNoteMonitor::noteReleased);
    QSignalSpy allReleased(&monitor, &MidiInputNoteMonitor::allNotesReleased);

    integrator.messageCallback(talcs::MidiMessage::noteOn(1, 60, 0.8f));
    integrator.messageCallback(talcs::MidiMessage::noteOff(1, 60));
    // A note on with velocity zero is the running-status form of a note off.
    integrator.messageCallback(talcs::MidiMessage::noteOn(1, 62, 0.0f));
    QCOMPARE(pressed.count(), 1);
    QCOMPARE(pressed.at(0).at(0).toInt(), 60);
    QCOMPARE(released.count(), 2);
    QCOMPARE(released.at(0).at(0).toInt(), 60);
    QCOMPARE(released.at(1).at(0).toInt(), 62);

    integrator.messageCallback(talcs::MidiMessage::allNotesOff(1));
    QCOMPARE(allReleased.count(), 1);
    integrator.messageCallback(talcs::MidiMessage::allSoundOff(1));
    QCOMPARE(allReleased.count(), 2);

    // Detaching stops the reports.
    monitor.attachTo(nullptr);
    integrator.messageCallback(talcs::MidiMessage::noteOn(1, 64, 0.8f));
    QCOMPARE(pressed.count(), 1);
}

void ApplicationGuiTests::pianoAuxiliaryViewsNavigateWithoutChangingTheDocument() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto *integrator = AudioSystem::midiSystem()->integrator();
    QVERIFY(integrator);
    KeyboardMidiReceipt receipt(*integrator);
    TestSupport::PianoRollWindow window;
    auto &editor = window.view();
    editor.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { editor.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(window, {800, 420});
    auto *keyboard = editor.findChild<PianoKeyboardItem *>();
    QVERIFY(keyboard);
    QTRY_VERIFY(keyboard->isVisible());
    const auto before = context->m_coreRuntime->documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    for (int key : {60, 72}) {
        QVERIFY(editor.setPitchViewport(key, 1.0));
        QCoreApplication::processEvents();
        const QPoint position(qRound(keyboard->width() * 0.85), keyboard->height() / 2);
        TestSupport::pianoMouseClick(keyboard, Qt::LeftButton, Qt::NoModifier, position);
        QCOMPARE(receipt.events, (QList<NoteEvent>{
                                     {key, true },
                                     {key, false}
        }));
        receipt.events.clear();
    }
    const auto beforeKeyZoom = editor.viewState();
    const auto position = keyboard->boundingRect().center();
    QWheelEvent wheel(keyboard->mapToScene(position), keyboard->mapToGlobal(position), {}, {0, -120},
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&window, &wheel);
    QTRY_VERIFY(editor.viewState().verticalScale < beforeKeyZoom.verticalScale);
    QCOMPARE(editor.viewState().centerKeyIndex, beforeKeyZoom.centerKeyIndex);
    QVERIFY(wheel.isAccepted());

    auto *phonemes = editor.findChild<PhonemeItem *>();
    QVERIFY(phonemes && phonemes->isVisible());
    QVERIFY(editor.setTimeViewport(2400, 1.0));
    const auto beforePhonemeZoom = editor.viewState();
    const auto phonemePosition = phonemes->boundingRect().center();
    const auto wheelOnPhonemes = [&](int delta, Qt::KeyboardModifiers modifiers) {
        QWheelEvent event(phonemes->mapToScene(phonemePosition), phonemes->mapToGlobal(phonemePosition),
                          {}, {0, delta}, Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&window, &event);
        QVERIFY(event.isAccepted());
    };
    wheelOnPhonemes(120, Qt::ControlModifier);
    QTRY_VERIFY(editor.viewState().horizontalScale > beforePhonemeZoom.horizontalScale);
    QCOMPARE(editor.viewState().centerKeyIndex, beforePhonemeZoom.centerKeyIndex);
    QCOMPARE(editor.viewState().verticalScale, beforePhonemeZoom.verticalScale);
    const auto beforePhonemeScroll = editor.viewState();
    wheelOnPhonemes(-120, Qt::ShiftModifier);
    QTRY_VERIFY(editor.viewState().centerTick > beforePhonemeScroll.centerTick);
    QCOMPARE(editor.viewState().horizontalScale, beforePhonemeScroll.horizontalScale);
    QVERIFY(receipt.events.isEmpty());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

