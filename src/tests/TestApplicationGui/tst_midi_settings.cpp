#include "tst_application_gui.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/MidiInputWorker.h"
#include "Modules/Audio/subsystem/MidiSystem.h"
#include "Modules/Audio/subsystem/OutputSystem.h"
#include "Modules/Audio/utils/MidiInputNoteMonitor.h"
#include "Modules/Audio/utils/MidiPortList.h"
#include "Modules/Audio/utils/SettingPagesSynthHelper.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/MidiPage.h"
#include "UI/Controls/EnvelopeCurveView.h"
#include "UI/Controls/PianoKeyboardItem.h"

#include <lite/History/HistoryManager.h>
#include <TalcsCore/AudioBuffer.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsCore/NoteSynthesizer.h>
#include <TalcsMidi/MidiInputEvent.h>
#include <TalcsMidi/MidiMessage.h>
#include <TalcsMidi/MidiMessageListener.h>
#include <TalcsMidi/MidiNoteSynthesizer.h>

#include <QApplication>
#include <QClipboard>
#include <QKeySequence>
#include <QLocale>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QtTest/QTest>
#include <QTimer>
#include <QTouchEvent>

#include <atomic>
#include <cmath>
#include <functional>
#include <memory>

using TestSupport::openOptionsPage;

namespace {
    struct PreviewNoteEvent {
        int key;
        bool on;
        bool operator==(const PreviewNoteEvent &) const = default;
    };

    bool isSilent(const talcs::AudioBuffer &buffer) {
        for (int channel = 0; channel < buffer.channelCount(); ++channel) {
            for (qint64 sample = 0; sample < buffer.sampleCount(); ++sample) {
                if (buffer.sample(channel, sample) != 0.0f)
                    return false;
            }
        }
        return true;
    }

    /// Collects the notes the settings page's live preview chain receives. The
    /// chain is page-local, so every message comes from the keyboard under test.
    class PreviewNoteReceipt final : public talcs::MidiMessageListener {
    public:
        explicit PreviewNoteReceipt(talcs::MidiMessageIntegrator &integrator)
            : m_integrator(integrator) {
            m_integrator.flush();
            m_integrator.addFilter(this);
        }

        ~PreviewNoteReceipt() override {
            m_integrator.removeFilter(this);
            m_integrator.flush();
        }

        QList<PreviewNoteEvent> events;

    protected:
        bool processMessage(const talcs::MidiMessage &message) override {
            if (message.isNoteOnOrOff())
                events.append({message.getNoteNumber(), message.isNoteOn()});
            return false;
        }

    private:
        talcs::MidiMessageIntegrator &m_integrator;
    };

    class TestMidiInput final : public MidiInputBackend {
    public:
        std::function<std::optional<QStringList>()> poll;
        std::function<bool(int, const QString &)> accept;
        std::function<void()> disconnect;

        std::optional<QStringList> enumerate() override {
            return poll();
        }

        bool open(int index, const QString &name, talcs::MidiMessageListener *,
                  QString &) override {
            if (!accept(index, name))
                return false;
            m_open = true;
            return true;
        }

        bool isReady() const override {
            return m_open;
        }

        void close() override {
            if (m_open && disconnect)
                disconnect();
            m_open = false;
        }

    private:
        bool m_open = false;
    };

    struct DriverGate {
        QSemaphore entered;
        QSemaphore resume;
        std::atomic_bool timedOut = false;

        void block() {
            entered.release();
            if (!resume.tryAcquire(1, 5000))
                timedOut = true;
        }
    };
}

void ApplicationGuiTests::midiPageSynthInputsPersistWithoutPlayback() {
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    QVERIFY(!AudioSystem::outputSystem()->isReady());
    auto *midi = AudioSystem::midiSystem();
    auto *synthesizer = midi->synthesizer()->noteSynthesizer();
    const auto originalFrequency = midi->synthesizer()->frequencyOfA();
    const auto originalAttack = synthesizer->attackTime();
    const auto originalDecay = synthesizer->decayTime();
    const auto originalRelease = synthesizer->releaseTime();
    const auto originalRatio = synthesizer->decayRatio();
    const auto storedFrequency = original.get().audio.midiSynthesizerFrequencyOfA;
    const auto restore = qScopeGuard([&] {
        const auto &audio = original.get().audio;
        midi->setGenerator(audio.midiSynthesizerGenerator);
        midi->setAmplitudeDecibel(audio.midiSynthesizerAmplitude);
        midi->setAttackMsec(audio.midiSynthesizerAttackMilliseconds);
        midi->setDecayMsec(audio.midiSynthesizerDecayMilliseconds);
        midi->setDecayRatio(audio.midiSynthesizerDecayRatio);
        midi->setReleaseMsec(audio.midiSynthesizerReleaseMilliseconds);
        midi->synthesizer()->setFrequencyOfA(originalFrequency);
        synthesizer->setAttackTime(originalAttack);
        synthesizer->setDecayTime(originalDecay);
        synthesizer->setReleaseTime(originalRelease);
        synthesizer->setDecayRatio(originalRatio);
        QVERIFY(runtime.settings().updateAudio({}, audio));
    });
    const auto before = runtime.documentVersion();
    const auto *beforeUndo = historyManager->nextUndoEntry();
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Midi);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<MidiPage *>();
        QVERIFY(page);
        auto *sineTile = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiWaveSine"));
        auto *squareTile = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiWaveSquare"));
        auto *amplitude = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiAmplitude"));
        auto *attack = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiAttack"));
        auto *decay = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiDecay"));
        auto *sustain = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiSustain"));
        auto *release = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiRelease"));
        auto *envelope = qobject_cast<EnvelopeCurveView *>(TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiEnvelopeView")));
        auto *helper = page->findChild<SettingPageSynthHelper *>();
        QVERIFY(sineTile && squareTile && amplitude && attack && decay && sustain && release &&
                envelope && helper);

        // The waveform tiles are exclusive and drive the live preview chain.
        TestSupport::clickSetting(panel, squareTile);
        QVERIFY(squareTile->property("checked").toBool());
        QVERIFY(!sineTile->property("checked").toBool());
        QCOMPARE(helper->m_cachedGenerator, int(talcs::NoteSynthesizer::Square));

        TestSupport::enterSettingText(panel, amplitude->property("contentItem").value<QQuickItem *>(), QLocale().toString(-12.0));
        TestSupport::enterSettingText(panel, attack->property("contentItem").value<QQuickItem *>(),
                                      QStringLiteral("45/3"));
        TestSupport::enterSettingText(panel, decay->property("contentItem").value<QQuickItem *>(), QStringLiteral("250"));
        TestSupport::enterSettingText(panel, sustain->property("contentItem").value<QQuickItem *>(), QStringLiteral("35"));
        TestSupport::enterSettingText(panel, release->property("contentItem").value<QQuickItem *>(), QStringLiteral("25"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(amplitude->property("numericValue").toDouble(), -12.0);
        QCOMPARE(attack->property("numericValue").toInt(), 15);
        QCOMPARE(decay->property("numericValue").toInt(), 250);
        QCOMPARE(sustain->property("numericValue").toInt(), 35);
        QCOMPARE(release->property("numericValue").toInt(), 25);
        QVERIFY(std::abs(helper->m_testMixer.gain() - 0.25118864f) < 1e-6f);
        QCOMPARE(helper->m_testSynthesizer.decayRatio(), 0.35);
        // The curve shows the values the boxes carry.
        QCOMPARE(envelope->attack(), 15);
        QCOMPARE(envelope->decay(), 250);
        QCOMPARE(envelope->sustain(), 0.35);
        QCOMPARE(envelope->release(), 25);

        auto *attackEdit = attack->property("contentItem").value<QQuickItem *>();
        QVERIFY(attackEdit);
        const auto overArrow = attack->mapToScene({attack->width() - 16, attack->height() / 2});
        TestSupport::clickTextEditAction(
            *attackEdit, QCoreApplication::translate("SVS::ExpressionSpinBox", "Step Up"),
            overArrow.toPoint());
        QCOMPARE(envelope->attack(), 16);
        QTRY_VERIFY(attackEdit->hasActiveFocus());
        TestSupport::clickTextEditAction(
            *attackEdit, QCoreApplication::translate("SVS::ExpressionSpinBox", "Step Down"));
        QCOMPARE(envelope->attack(), 15);

        // The left and right step buttons still control the same envelope.
        const auto clickStep = [&](int rightInset) {
            const auto at = attack->mapToScene({attack->width() - rightInset, attack->height() / 2});
            QTest::mouseClick(&panel, Qt::LeftButton, {}, at.toPoint());
        };
        clickStep(40);
        QCOMPARE(envelope->attack(), 16);
        clickStep(16);
        QCOMPARE(envelope->attack(), 15);

        // Dragging the sustain node edits the same value as the box.
        TestSupport::revealSetting(panel, envelope);
        const auto sustainNode = envelope->handlePosition(EnvelopeCurveView::Handle::DecaySustain);
        QVERIFY(!sustainNode.isNull());
        const auto raisedNode = sustainNode - QPointF(0, 20);
        QTest::mousePress(&panel, Qt::LeftButton, {}, envelope->mapToScene(sustainNode).toPoint());
        QTest::mouseMove(&panel, envelope->mapToScene(raisedNode).toPoint());
        QTest::mouseRelease(&panel, Qt::LeftButton, {}, envelope->mapToScene(raisedNode).toPoint());
        QVERIFY(sustain->property("numericValue").toInt() > 35);
        QCOMPARE(envelope->sustain(), sustain->property("numericValue").toInt() / 100.0);
        QCOMPARE(decay->property("numericValue").toInt(), 250);

        // The box drives the curve back to the typed value.
        TestSupport::enterSettingText(panel, sustain->property("contentItem").value<QQuickItem *>(), QStringLiteral("35"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(sustain->property("numericValue").toInt(), 35);
        QCOMPARE(envelope->sustain(), 0.35);

        // The page's keyboard is a C2-C6 bed of fixed 20px white keys, wired to
        // the live preview chain rather than the persisted MIDI system.
        auto *keyboard = qobject_cast<PianoKeyboardItem *>(TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiPreviewKeyboard")));
        auto *keyboardScroll = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("midiPreviewKeyboardScroll"));
        auto *viewport = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsPageViewport"));
        QVERIFY(keyboard && keyboardScroll && viewport);
        QVERIFY(keyboardScroll->isAncestorOf(keyboard));
        QCOMPARE(keyboard->size(), QSizeF(580, 64));
        const auto expandedWidth = viewport->width();
        panel.resize(900, panel.height());
        QTRY_VERIFY(viewport->width() < expandedWidth);
        QCOMPARE(viewport->property("contentWidth").toReal(), viewport->width());
        QVERIFY(keyboardScroll->width() >= keyboard->width());
        TestSupport::revealSetting(panel, keyboard);
        PreviewNoteReceipt receipt(helper->m_previewMidiIntegrator);
        // C4 is white key 14 of the bed.
        QTest::mouseClick(&panel, Qt::LeftButton, {}, keyboard->mapToScene(QPointF(14 * 20 + 10, 48)).toPoint());
        QCOMPARE(receipt.events, (QList<PreviewNoteEvent>{
                                     {60, true },
                                     {60, false}
        }));
        // A glissando that starts on a key must not scroll a narrow keyboard.
        panel.resize(700, panel.height());
        QTRY_VERIFY(keyboardScroll->width() < keyboard->width());
        TestSupport::revealSetting(panel, keyboard);
        const auto contentX = keyboardScroll->property("contentX").toReal();
        const auto c4 = keyboard->mapToScene(QPointF(290, 48)).toPoint();
        const auto b3 = keyboard->mapToScene(QPointF(270, 48)).toPoint();
        const auto a3 = keyboard->mapToScene(QPointF(250, 48)).toPoint();
        {
            receipt.events.clear();
            auto *touch = QTest::createTouchDevice();
            auto gesture = QTest::touchEvent(&panel, touch, false);
            gesture.press(0, c4).commit();
            auto releaseTouch = qScopeGuard([&] { gesture.release(0, c4).commit(); });
            QCOMPARE(receipt.events, (QList<PreviewNoteEvent>{{60, true}}));
            // Quick can coalesce touch moves until the next frame.
            gesture.move(0, b3).commit();
            QTRY_COMPARE(receipt.events.size(), 3);
            gesture.move(0, a3).commit();
            QTRY_COMPARE(receipt.events.size(), 5);
            gesture.release(0, a3).commit();
            releaseTouch.dismiss();
            QCOMPARE(receipt.events, (QList<PreviewNoteEvent>{
                {60, true}, {60, false}, {59, true}, {59, false}, {57, true}, {57, false}
            }));

            receipt.events.clear();
            gesture.press(1, c4).commit();
            auto releaseCancelledTouch = qScopeGuard([&] { gesture.release(1, c4).commit(); });
            QCOMPARE(receipt.events, (QList<PreviewNoteEvent>{{60, true}}));
            QTouchEvent cancel(QEvent::TouchCancel, touch);
            QApplication::sendEvent(&panel, &cancel);
            QCOMPARE(receipt.events, (QList<PreviewNoteEvent>{{60, true}, {60, false}}));
            gesture.release(1, c4).commit();
            releaseCancelledTouch.dismiss();
            QCOMPARE(receipt.events, (QList<PreviewNoteEvent>{{60, true}, {60, false}}));
            QCOMPARE(keyboardScroll->property("contentX").toReal(), contentX);
        }
        // Drag the bottom track to the end and play the revealed C6.
        receipt.events.clear();
        const auto trackPoint = [&](qreal x) {
            return keyboardScroll->mapToScene({x, keyboardScroll->height() + 8}).toPoint();
        };
        QTest::mousePress(&panel, Qt::LeftButton, {}, trackPoint(keyboardScroll->width() / 2));
        QTest::mouseMove(&panel, trackPoint(keyboardScroll->width() - 1));
        QTest::mouseRelease(&panel, Qt::LeftButton, {}, trackPoint(keyboardScroll->width() - 1));
        QVERIFY(receipt.events.isEmpty());
        QVERIFY(keyboardScroll->property("atXEnd").toBool());
        QTest::mouseClick(&panel, Qt::LeftButton, {},
                          keyboardScroll->mapToScene({keyboardScroll->width() - 10, 48}).toPoint());
        QCOMPARE(receipt.events, (QList<PreviewNoteEvent>{{84, true}, {84, false}}));
        // The press syncs the unsaved control values into the live chain.
        const auto previewConfig = helper->m_previewMidiSynthesizer.noteSynthesizer()->config();
        const auto scoreConfig = helper->m_testSynthesizer.config();
        QCOMPARE(previewConfig.attackTime(), scoreConfig.attackTime());
        QCOMPARE(previewConfig.decayTime(), scoreConfig.decayTime());
        QCOMPARE(previewConfig.releaseTime(), scoreConfig.releaseTime());
        QCOMPARE(previewConfig.decayRatio(), scoreConfig.decayRatio());
        // The page does not expose the A4 frequency, so the preview keeps
        // concert pitch whatever the stored setting says.
        QCOMPARE(helper->m_previewMidiSynthesizer.frequencyOfA(), 440.0);

        // The page mirrors an attached MIDI keyboard. The monitor watches the
        // MIDI system's integrator, which is what the input device feeds.
        QVERIFY(page->findChild<MidiInputNoteMonitor *>());
        auto *midiIntegrator = AudioSystem::midiSystem()->integrator();
        QVERIFY(midiIntegrator);
        midiIntegrator->messageCallback(talcs::MidiMessage::noteOn(1, 64, 0.8f));
        QVERIFY(keyboard->isKeyHeld(64));
        midiIntegrator->messageCallback(talcs::MidiMessage::allNotesOff(1));
        QVERIFY(!keyboard->isKeyHeld(64));

        // An attached keyboard plays through the input synthesizer, so the page
        // mirrors the unsaved values there while it is open.
        QCOMPARE(synthesizer->attackTime(), qint64{720});
        QCOMPARE(synthesizer->decayTime(), qint64{12000});
        QCOMPARE(synthesizer->releaseTime(), qint64{1200});
        QCOMPARE(synthesizer->decayRatio(), 0.35);

        // Nothing reaches the settings before the page closes.
        const auto unchanged = runtime.settings().getSettings();
        QVERIFY(unchanged);
        QCOMPARE(unchanged.get().audio.midiSynthesizerGenerator,
                 original.get().audio.midiSynthesizerGenerator);
        QCOMPARE(unchanged.get().audio.midiSynthesizerAttackMilliseconds,
                 original.get().audio.midiSynthesizerAttackMilliseconds);
        QCOMPARE(unchanged.get().audio.midiSynthesizerFrequencyOfA, storedFrequency);
        TestSupport::FileWriteBlocker blocked(appOptions->configPath());
        QVERIFY(blocked.block());
        auto *closeButton = panel.rootObject()->property("closeButton").value<QQuickItem *>();
        if (closeButton && closeButton->isVisible()) {
            const auto position = closeButton->mapToScene(closeButton->boundingRect().center());
            QTest::mouseClick(&panel, Qt::LeftButton, {}, position.toPoint());
        } else {
            QVERIFY(!panel.close());
        }
        auto *midiContent = TestSupport::currentSettingsContent(panel);
        auto *error = TestSupport::settingsItem(midiContent, QStringLiteral("settingsWriteError"));
        QTRY_VERIFY(error && error->isVisible() && !error->property("text").toString().isEmpty());
        QVERIFY(panel.isVisible());
        const auto rejected = runtime.settings().getSettings();
        QVERIFY(rejected);
        QCOMPARE(rejected.get().audio, unchanged.get().audio);
        QVERIFY(blocked.restore());
        QVERIFY(panel.close());
    }
    QCOMPARE(midi->generator(), int(talcs::NoteSynthesizer::Square));
    QCOMPARE(midi->amplitudeDecibel(), -12.0);
    QCOMPARE(midi->attackMsec(), 15);
    QCOMPARE(midi->decayMsec(), 250);
    QCOMPARE(midi->decayRatio(), 0.35);
    QCOMPARE(midi->releaseMsec(), 25);
    QCOMPARE(synthesizer->attackTime(), qint64{720});
    QCOMPARE(synthesizer->decayTime(), qint64{12000});
    QCOMPARE(synthesizer->releaseTime(), qint64{1200});
    QCOMPARE(synthesizer->decayRatio(), 0.35);
    // The hidden A4 setting keeps its stored value and never retunes the
    // synthesizer.
    QCOMPARE(midi->frequencyOfA(), storedFrequency);
    QCOMPARE(midi->synthesizer()->frequencyOfA(), 440.0);
    {
        AppOptions stored;
        const auto &audio = stored.audio()->obj;
        QCOMPARE(audio.value("midiSynthesizerGenerator").toInt(),
                 int(talcs::NoteSynthesizer::Square));
        QCOMPARE(audio.value("midiSynthesizerAmplitude").toDouble(), -12.0);
        QCOMPARE(audio.value("midiSynthesizerAttackMsec").toInt(), 15);
        QCOMPARE(audio.value("midiSynthesizerDecayMsec").toInt(), 250);
        QCOMPARE(audio.value("midiSynthesizerDecayRatio").toDouble(), 0.35);
        QCOMPARE(audio.value("midiSynthesizerReleaseMsec").toInt(), 25);
        QCOMPARE(audio.value("midiSynthesizerFrequencyOfA").toDouble(), storedFrequency);
    }
    {
        AppOptionsDialog reopened;
        openOptionsPage(reopened, AppOptionsGlobal::Midi);
        if (QTest::currentTestFailed())
            return;
        auto *page = reopened.findChild<MidiPage *>();
        QVERIFY(page);
        auto *squareTile = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("midiWaveSquare"));
        auto *triangleTile = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("midiWaveTriangle"));
        auto *amplitude = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("midiAmplitude"));
        auto *attack = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("midiAttack"));
        auto *decay = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("midiDecay"));
        auto *sustain = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("midiSustain"));
        auto *release = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("midiRelease"));
        auto *reset = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("midiSynthReset"));
        auto *helper = page->findChild<SettingPageSynthHelper *>();
        QVERIFY(squareTile && triangleTile && amplitude && attack && decay && sustain && release &&
                reset && helper);
        QVERIFY(squareTile->property("checked").toBool());
        QCOMPARE(attack->property("numericValue").toInt(), 15);
        QCOMPARE(sustain->property("numericValue").toInt(), 35);

        // Restoring the defaults covers the waveform, the amplitude and the
        // envelope, and closing the page persists them.
        TestSupport::clickSetting(reopened, reset);
        QVERIFY(triangleTile->property("checked").toBool());
        QCOMPARE(amplitude->property("numericValue").toDouble(), -9.0);
        QCOMPARE(attack->property("numericValue").toInt(), 10);
        QCOMPARE(decay->property("numericValue").toInt(), 1000);
        QCOMPARE(sustain->property("numericValue").toInt(), 50);
        QCOMPARE(release->property("numericValue").toInt(), 50);
        QCOMPARE(helper->m_cachedGenerator, int(talcs::NoteSynthesizer::Triangle));
        QVERIFY(std::abs(helper->m_testMixer.gain() - 0.3548134f) < 1e-6f);
        reopened.close();
    }
    QCOMPARE(midi->generator(), int(talcs::NoteSynthesizer::Triangle));
    QCOMPARE(midi->amplitudeDecibel(), -9.0);
    QCOMPARE(midi->attackMsec(), 10);
    QCOMPARE(midi->decayMsec(), 1000);
    QCOMPARE(midi->decayRatio(), 0.5);
    QCOMPARE(midi->releaseMsec(), 50);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
    QVERIFY(!AudioSystem::outputSystem()->isReady());
}

void ApplicationGuiTests::midiEnvelopeCurveHandleDrags() {
    QQuickWindow window;
    window.resize(600, 160);
    EnvelopeCurveView view(window.contentItem());
    view.setDefaults(10, 1000, 0.5, 50);
    view.setAttack(20);
    view.setDecay(400);
    view.setSustain(0.5);
    view.setRelease(40);
    view.setSize(QSizeF(600, 160));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    const auto drag = [&view, &window](const EnvelopeCurveView::Handle handle, const QPointF &offset) {
        const auto from = view.handlePosition(handle);
        const auto to = from + offset;
        QTest::mousePress(&window, Qt::LeftButton, {}, from.toPoint());
        QTest::mouseMove(&window, to.toPoint());
        QTest::mouseRelease(&window, Qt::LeftButton, {}, to.toPoint());
    };

    // The attack and the release only take the horizontal movement.
    const auto attackNode = view.handlePosition(EnvelopeCurveView::Handle::Attack);
    drag(EnvelopeCurveView::Handle::Attack, {30, 30});
    QCOMPARE(view.decay(), 400);
    QCOMPARE(view.sustain(), 0.5);
    QCOMPARE(view.release(), 40);
    QCOMPARE(view.handlePosition(EnvelopeCurveView::Handle::Attack).y(), attackNode.y());
    QVERIFY(std::abs(view.handlePosition(EnvelopeCurveView::Handle::Attack).x() -
                     (attackNode.x() + 30)) < 1.5);
    const auto attackAfterDrag = view.attack();
    QVERIFY(attackAfterDrag > 20);

    const auto releaseNode = view.handlePosition(EnvelopeCurveView::Handle::Release);
    drag(EnvelopeCurveView::Handle::Release, {20, -30});
    QCOMPARE(view.attack(), attackAfterDrag);
    QCOMPARE(view.decay(), 400);
    QCOMPARE(view.sustain(), 0.5);
    QCOMPARE(view.handlePosition(EnvelopeCurveView::Handle::Release).y(), releaseNode.y());
    QVERIFY(std::abs(view.handlePosition(EnvelopeCurveView::Handle::Release).x() -
                     (releaseNode.x() + 20)) < 1.5);
    const auto releaseAfterDrag = view.release();
    QVERIFY(releaseAfterDrag > 40);

    // The decay node moves in both directions: horizontally it sets the decay,
    // vertically the sustain level.
    const auto sustainNode = view.handlePosition(EnvelopeCurveView::Handle::DecaySustain);
    drag(EnvelopeCurveView::Handle::DecaySustain, {-40, -20});
    QCOMPARE(view.attack(), attackAfterDrag);
    QCOMPARE(view.release(), releaseAfterDrag);
    QVERIFY(view.decay() < 400);
    QVERIFY(view.sustain() > 0.5);
    const auto draggedNode = view.handlePosition(EnvelopeCurveView::Handle::DecaySustain);
    QVERIFY(std::abs(draggedNode.x() - (sustainNode.x() - 40)) < 2.0);
    QVERIFY(std::abs(draggedNode.y() - (sustainNode.y() - 20)) < 2.0);

    // Dragging past the end of the window stops at the supported maximum.
    drag(EnvelopeCurveView::Handle::Release, {800, 0});
    QCOMPARE(view.release(), EnvelopeCurveView::kMaxReleaseMsec);

    // A double click on the decay node restores the decay and the sustain, and
    // leaves the other two values alone.
    QTest::mouseDClick(&window, Qt::LeftButton, {},
                       view.handlePosition(EnvelopeCurveView::Handle::DecaySustain).toPoint());
    QCOMPARE(view.decay(), 1000);
    QCOMPARE(view.sustain(), 0.5);
    QCOMPARE(view.attack(), attackAfterDrag);
    QCOMPARE(view.release(), EnvelopeCurveView::kMaxReleaseMsec);
}

void ApplicationGuiTests::midiEnvelopeCurvePlayheadFollowsTheCurve() {
    // Step the playhead from this counter instead of the wall clock: the
    // checkpoints below describe instants of the envelope, and a busy runner
    // cannot be trusted to sample them in time.
    qint64 clock = 0;
    EnvelopeCurveView view;
    view.setAttack(100);
    view.setDecay(300);
    view.setSustain(0.5);
    view.setRelease(100);
    view.setSize(QSizeF(600, 160));
    view.setElapsedTimeSource([&clock] { return clock; });

    const auto peakNode = view.handlePosition(EnvelopeCurveView::Handle::Attack);
    const auto sustainNode = view.handlePosition(EnvelopeCurveView::Handle::DecaySustain);
    const auto releaseNode = view.handlePosition(EnvelopeCurveView::Handle::Release);
    QVERIFY(!peakNode.isNull() && !sustainNode.isNull() && !releaseNode.isNull());
    QVERIFY(peakNode.y() < sustainNode.y());

    // A held note climbs away from the baseline, rests on the decay node while
    // the decay runs, and stays there for as long as the key is held.
    view.noteOn(60);
    clock = 50;
    const auto attacking = view.voicePosition(60);
    QVERIFY(attacking.x() > 0.0 && attacking.x() < peakNode.x());
    QVERIFY(attacking.y() < releaseNode.y() - 4.0);
    clock = 400;
    QVERIFY(std::abs(view.voicePosition(60).x() - sustainNode.x()) < 1.0);
    QVERIFY(std::abs(view.voicePosition(60).y() - sustainNode.y()) < 1.0);
    clock = 5000;
    QVERIFY(std::abs(view.voicePosition(60).x() - sustainNode.x()) < 1.0);
    QVERIFY(std::abs(view.voicePosition(60).y() - sustainNode.y()) < 1.0);

    // Releasing walks the release segment from the sustain node to the last one.
    view.noteOff(60);
    clock = 5050;
    const auto releasing = view.voicePosition(60);
    QVERIFY(releasing.x() > sustainNode.x() + 1.0);
    QVERIFY(releasing.x() < releaseNode.x() - 1.0);
    QVERIFY(releasing.y() > sustainNode.y());
    clock = 5100;
    QVERIFY(std::abs(view.voicePosition(60).x() - releaseNode.x()) < 1.5);
    QVERIFY(std::abs(view.voicePosition(60).y() - releaseNode.y()) < 1.5);

    // A release before the decay reached the sustain node keeps the dot on the
    // drawn decay curve: it neither jumps to the sustain node nor leaves the
    // curve, and it fades out.
    clock = 20000;
    view.noteOn(62);
    clock = 20150;
    view.noteOff(62);
    const auto early = view.voicePosition(62);
    QVERIFY(early.x() < sustainNode.x() - 1.0);
    QVERIFY(early.y() < sustainNode.y() - 2.0);

    // The faded dot is dropped once its release tail passed.
    clock = 20900;
    QTRY_VERIFY_WITH_TIMEOUT(view.voicePosition(62).isNull(), 1500);

    // Two keys keep two dots, and all notes off clears them at once.
    view.noteOn(64);
    view.noteOn(67);
    QVERIFY(!view.voicePosition(64).isNull());
    QVERIFY(!view.voicePosition(67).isNull());
    view.allNotesOff();
    QVERIFY(view.voicePosition(64).isNull());
    QVERIFY(view.voicePosition(67).isNull());
}

void ApplicationGuiTests::midiAutoPickFallsBackToAnotherPort() {
    const auto original = AudioSettings::midiDeviceId();
    const auto restore = qScopeGuard([&] { AudioSettings::setMidiDeviceId(original); });
    auto driver = std::make_unique<TestMidiInput>();
    driver->poll = [] { return QStringList{"Busy", "Keyboard"}; };
    driver->accept = [](int index, const QString &name) {
        return index == 1 && name == QStringLiteral("Keyboard");
    };
    MidiSystem system(std::move(driver), nullptr);
    system.refreshDevices();
    QTRY_VERIFY(system.isDeviceReady());
    QCOMPARE(MidiPortList::nameOf(system.deviceId()), QStringLiteral("Keyboard"));
    QCOMPARE(AudioSettings::midiDeviceId(), system.deviceId());
}

void ApplicationGuiTests::midiBlockedDriverDoesNotHoldShutdown_data() {
    QTest::addColumn<QString>("operation");
    QTest::newRow("enumerate") << QStringLiteral("enumerate");
    QTest::newRow("open") << QStringLiteral("open");
    QTest::newRow("close") << QStringLiteral("close");
}

void ApplicationGuiTests::midiBlockedDriverDoesNotHoldShutdown() {
    QFETCH(QString, operation);
    const auto original = AudioSettings::midiDeviceId();
    const auto restore = qScopeGuard([&] { AudioSettings::setMidiDeviceId(original); });
    auto gate = std::make_shared<DriverGate>();
    const std::weak_ptr<DriverGate> lifetime = gate;
    const auto release = qScopeGuard([&] {
        if (gate)
            gate->resume.release();
    });
    auto driver = std::make_unique<TestMidiInput>();
    driver->poll = [gate, operation] {
        if (operation == "enumerate")
            gate->block();
        return QStringList{"Keyboard"};
    };
    driver->accept = [gate, operation](int, const QString &) {
        if (operation == "open")
            gate->block();
        return true;
    };
    if (operation == "close")
        driver->disconnect = [gate] { gate->block(); };
    auto system = std::make_unique<MidiSystem>(std::move(driver), nullptr);
    system->refreshDevices();
    if (operation == "close") {
        QTRY_VERIFY(system->isDeviceReady());
    } else {
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered.available(), 2000);
        for (int i = 0; i < 10; ++i)
            system->refreshDevices();
        QVERIFY(!system->isDeviceReady());
    }
    const auto saved = AudioSettings::midiDeviceId();
    system.reset();
    QTRY_VERIFY_WITH_TIMEOUT(gate->entered.available(), 2000);
    bool responsive = false;
    QObject receiver;
    QTimer::singleShot(0, &receiver, [&] { responsive = true; });
    QTRY_VERIFY_WITH_TIMEOUT(responsive, 1000);
    QVERIFY(!gate->timedOut);
    QCOMPARE(gate->entered.available(), 1);
    gate->resume.release();
    gate.reset();
    QTRY_VERIFY_WITH_TIMEOUT(lifetime.expired(), 2000);
    QCOMPARE(AudioSettings::midiDeviceId(), saved);
}

void ApplicationGuiTests::midiPendingSelectionUsesFreshPorts() {
    const auto original = AudioSettings::midiDeviceId();
    const auto restore = qScopeGuard([&] { AudioSettings::setMidiDeviceId(original); });
    const auto gate = std::make_shared<DriverGate>();
    const auto release = qScopeGuard([gate] { gate->resume.release(); });
    auto driver = std::make_unique<TestMidiInput>();
    driver->poll = [gate, poll = 0]() mutable {
        if (++poll == 2)
            gate->block();
        return poll < 3 ? QStringList{"A", "B", "C"} : QStringList{"C", "B", "A"};
    };
    driver->accept = [](int index, const QString &name) {
        return index == 0 && (name == "A" || name == "C");
    };
    MidiSystem system(std::move(driver), nullptr);
    system.refreshDevices();
    QTRY_VERIFY(system.isDeviceReady());
    const auto ids = system.ports().ids();
    QCOMPARE(ids.size(), 3);
    system.refreshDevices();
    QTRY_VERIFY_WITH_TIMEOUT(gate->entered.available(), 2000);
    bool superseded = false;
    system.requestDevice(ids.at(1), [&](bool) { superseded = true; });
    std::optional<bool> selected;
    system.requestDevice(ids.at(2), [&](bool success) { selected = success; });
    QCOMPARE(AudioSettings::midiDeviceId(), ids.at(0));
    gate->resume.release();
    QTRY_VERIFY(selected.has_value());
    QVERIFY(*selected && !superseded && !gate->timedOut);
    QCOMPARE(system.deviceId(), ids.at(2));
    QCOMPARE(AudioSettings::midiDeviceId(), ids.at(2));
}

void ApplicationGuiTests::midiPollFailureKeepsTheKnownPorts() {
    const auto original = AudioSettings::midiDeviceId();
    const auto restore = qScopeGuard([&] { AudioSettings::setMidiDeviceId(original); });
    auto driver = std::make_unique<TestMidiInput>();
    driver->poll = [poll = 0]() mutable -> std::optional<QStringList> {
        switch (++poll) {
            case 1:
                return QStringList{"A", "B"};
            case 2:
                return std::nullopt;
            case 3:
                return QStringList{};
            default:
                return QStringList{"B", "A"};
        }
    };
    driver->accept = [](int, const QString &) { return true; };
    MidiSystem system(std::move(driver), nullptr);
    QSignalSpy devicesChanged(&system, &MidiSystem::devicesChanged);
    system.refreshDevices();
    QTRY_VERIFY(system.isDeviceReady());
    const auto known = system.ports();
    QCOMPARE(known.ids().size(), 2);
    QCOMPARE(devicesChanged.count(), 1);

    // A failed query must not open B by its cached index or disconnect A.
    std::optional<bool> selected;
    system.requestDevice(known.ids().at(1), [&](bool success) { selected = success; });
    QTRY_VERIFY(selected.has_value());
    QVERIFY(!*selected);
    QCOMPARE(system.ports(), known);
    QVERIFY(system.isDeviceReady());
    QCOMPARE(system.deviceId(), known.ids().first());
    QCOMPARE(AudioSettings::midiDeviceId(), system.deviceId());
    QCOMPARE(devicesChanged.count(), 1);

    // An empty successful poll disconnects the keyboard. A later poll can reopen it.
    system.refreshDevices();
    QTRY_VERIFY(system.ports().isEmpty());
    QVERIFY(!system.isDeviceReady());
    system.refreshDevices();
    QTRY_VERIFY(system.isDeviceReady());
    QCOMPARE(system.deviceId(), known.ids().first());
    QCOMPARE(system.ports().ids().last(), system.deviceId());
}

void ApplicationGuiTests::midiPortIdentitySurvivesReenumeration() {
    const MidiPortList twoPorts({QStringLiteral("Port A"), QStringLiteral("Port B")});
    QCOMPARE(twoPorts.names(), (QStringList{QStringLiteral("Port A"), QStringLiteral("Port B")}));
    QCOMPARE(twoPorts.ids().size(), 2);
    QVERIFY(twoPorts.ids().at(0) != twoPorts.ids().at(1));
    QCOMPARE(MidiPortList::nameOf(twoPorts.ids().at(0)), QStringLiteral("Port A"));
    QCOMPARE(MidiPortList::nameOf(twoPorts.ids().at(1)), QStringLiteral("Port B"));
    // Enumerating the same ports again yields the same identities.
    QCOMPARE(MidiPortList({QStringLiteral("Port A"), QStringLiteral("Port B")}).ids(),
             twoPorts.ids());

    // A port keeps its identity when the enumeration order changes, so a
    // reordered port list must not look like a lost device.
    const auto idOfB = twoPorts.ids().at(1);
    const MidiPortList reordered({QStringLiteral("Port B"), QStringLiteral("Port A")});
    QVERIFY(reordered.contains(idOfB));
    QCOMPARE(reordered.deviceAction(idOfB, true), MidiPortList::DeviceAction::None);
    QCOMPARE(reordered.deviceAction(idOfB, false), MidiPortList::DeviceAction::Open);

    // Losing the port of an open device closes it, which is what stops the
    // notes it started.
    const MidiPortList withoutB({QStringLiteral("Port A")});
    QVERIFY(!withoutB.contains(idOfB));
    QCOMPARE(withoutB.deviceAction(idOfB, true), MidiPortList::DeviceAction::Close);
    QCOMPARE(withoutB.deviceAction(idOfB, false), MidiPortList::DeviceAction::None);
    // No device chosen yet: the caller follows the port list instead.
    QCOMPARE(withoutB.deviceAction(QString(), false), MidiPortList::DeviceAction::None);
    QCOMPARE(MidiPortList().deviceAction(QString(), false), MidiPortList::DeviceAction::None);

    // Ports sharing a name stay apart through their occurrence.
    const MidiPortList duplicates({QStringLiteral("Port A"), QStringLiteral("Port A")});
    QCOMPARE(duplicates.ids().size(), 2);
    QVERIFY(duplicates.ids().at(0) != duplicates.ids().at(1));
    QCOMPARE(MidiPortList::nameOf(duplicates.ids().at(1)), QStringLiteral("Port A"));

    // Removing either duplicate leaves the survivor holding an id of the pair,
    // so the open device no longer provably answers to that id and is closed.
    const MidiPortList oneDuplicate({QStringLiteral("Port A")});
    QVERIFY(oneDuplicate.contains(duplicates.ids().at(0)));
    QCOMPARE(oneDuplicate.deviceAction(duplicates.ids().at(0), true, duplicates),
             MidiPortList::DeviceAction::Close);
    QCOMPARE(oneDuplicate.deviceAction(duplicates.ids().at(1), true, duplicates),
             MidiPortList::DeviceAction::Close);
    // Plugging in another duplicate leaves the earlier occurrences alone.
    QCOMPARE(duplicates.deviceAction(oneDuplicate.ids().at(0), true, oneDuplicate),
             MidiPortList::DeviceAction::None);
    // A name that occurs once hands nothing over either.
    QCOMPARE(withoutB.deviceAction(twoPorts.ids().at(0), true, twoPorts),
             MidiPortList::DeviceAction::None);

    // A port name that looks like the identity encoding stays unambiguous.
    const MidiPortList quoted({QStringLiteral("[\"Port A\",0]")});
    QCOMPARE(MidiPortList::nameOf(quoted.ids().at(0)), QStringLiteral("[\"Port A\",0]"));
    QCOMPARE(quoted.deviceAction(twoPorts.ids().at(0), false), MidiPortList::DeviceAction::None);
}

void ApplicationGuiTests::midiSourceStopSilencesTheNotesOfThatSource() {
    constexpr qint64 blockSize = 256;
    constexpr double sampleRate = 48000.0;
    talcs::MidiNoteSynthesizer synthesizer;
    auto *noteSynthesizer = synthesizer.noteSynthesizer();
    // A long release tells a hard sound-off apart from a released note.
    auto config = noteSynthesizer->config();
    config.setAttackTime(blockSize / 4);
    config.setDecayTime(static_cast<qint64>(sampleRate));
    config.setDecayRatio(0.5);
    config.setReleaseTime(static_cast<qint64>(sampleRate));
    noteSynthesizer->setConfig(config);

    talcs::MidiMessageIntegrator integrator;
    QVERIFY(integrator.setStream(&synthesizer));
    QVERIFY(integrator.open(blockSize, sampleRate));

    talcs::AudioBuffer buffer(2, blockSize);
    const auto device = talcs::MidiInputEvent::createSourceId();
    const auto otherDevice = talcs::MidiInputEvent::createSourceId();
    QVERIFY(device != otherDevice);

    integrator.eventCallback(
        {talcs::MidiMessage::noteOn(1, 69, 1.0f), device, talcs::MidiInputEvent::Message});
    bool sounding = false;
    for (auto block = 0; block < 8 && !sounding; ++block) {
        QCOMPARE(integrator.read(&buffer), blockSize);
        sounding = !isSilent(buffer);
    }
    QVERIFY(sounding);

    // The loss of another source leaves this device's notes alone.
    integrator.eventCallback(
        {talcs::MidiMessage(), otherDevice, talcs::MidiInputEvent::SourceStopped});
    for (auto block = 0; block < 2; ++block) {
        QCOMPARE(integrator.read(&buffer), blockSize);
        QVERIFY(!isSilent(buffer));
    }

    // The loss of the source silences its note at once: no release tail.
    integrator.eventCallback({talcs::MidiMessage(), device, talcs::MidiInputEvent::SourceStopped});
    bool stopped = false;
    for (auto block = 0; block < 2 && !stopped; ++block) {
        QCOMPARE(integrator.read(&buffer), blockSize);
        stopped = isSilent(buffer);
    }
    QVERIFY(stopped);
}
