#include "tst_application_gui.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/FixtureAudioDriver.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Audio/AudioSettings.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/MidiSystem.h"
#include "Modules/Audio/subsystem/OutputSystem.h"
#include "Modules/Audio/utils/MidiInputNoteMonitor.h"
#include "Modules/Audio/utils/MidiPortList.h"
#include "Modules/Audio/utils/SettingPagesSynthHelper.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/AudioPage.h"
#include "UI/Dialogs/Options/Pages/MidiPage.h"
#include "UI/Controls/EnvelopeCurveView.h"
#include "UI/Controls/HorizontalPianoKeyboardView.h"

#include <lite/GUI/Controls/ComboBox.h>
#include <lite/GUI/Controls/SvsSeekbar.h>
#include <lite/GUI/Controls/SvsExpressionSpinBox.h>
#include <lite/GUI/Controls/SvsExpressionDoubleSpinBox.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/HistoryManager.h>
#include <TalcsCore/AudioBuffer.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsCore/NoteSynthesizer.h>
#include <TalcsDevice/AudioDriverManager.h>
#include <TalcsMidi/MidiInputEvent.h>
#include <TalcsMidi/MidiMessage.h>
#include <TalcsMidi/MidiMessageListener.h>
#include <TalcsMidi/MidiNoteSynthesizer.h>

#include <QApplication>
#include <QClipboard>
#include <QKeySequence>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSignalSpy>
#include <QFile>
#include <QDir>
#include <QtTest/QTest>
#include <QAbstractItemView>
#include <QMessageBox>
#include <QTimer>
#include <QToolButton>

#include <cmath>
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

    using TestSupport::FixtureAudioDevice;
    using TestSupport::FixtureAudioDriver;

    template <typename SpinBox>
    void enterNumber(IOptionPage &page, SpinBox *spin, const QString &text) {
        QVERIFY(spin);
        page.ensureWidgetVisible(spin);
        QCoreApplication::processEvents();
        QVERIFY(spin->isEnabled());
        auto *editor = spin->template findChild<QLineEdit *>();
        QVERIFY(editor);
        QTest::mouseClick(editor, Qt::LeftButton);
        QTRY_VERIFY2(
            editor->hasFocus(),
            qPrintable(
                QStringLiteral("input=%1 focus=%2 popup=%3 visible-center=%4")
                    .arg(spin->objectName(),
                         QApplication::focusWidget() ? QApplication::focusWidget()->objectName()
                                                     : QStringLiteral("none"),
                         QApplication::activePopupWidget()
                             ? QString::fromLatin1(
                                   QApplication::activePopupWidget()->metaObject()->className())
                             : QStringLiteral("none"))
                    .arg(editor->visibleRegion().contains(editor->rect().center()))));
        QTest::keySequence(editor, QKeySequence::SelectAll);
        QTest::keyClicks(editor, text);
        QTest::keyClick(editor, Qt::Key_Tab);
    }

    void chooseValue(IOptionPage &page, ComboBox *combo, const QVariant &value,
                     bool expectSelected = true) {
        QVERIFY(combo);
        const auto index = combo->findData(value);
        QVERIFY(index >= 0);
        page.ensureWidgetVisible(combo);
        QCoreApplication::processEvents();
        QTest::mouseClick(combo, Qt::LeftButton);
        auto *items = combo->view();
        QTRY_VERIFY(items->isVisible());
        QTest::keyClick(items, Qt::Key_Home);
        for (int row = 0; row < index; ++row)
            QTest::keyClick(items, Qt::Key_Down);
        QTest::keyClick(items, Qt::Key_Return);
        if (expectSelected)
            QTRY_COMPARE(combo->currentIndex(), index);
        QTRY_VERIFY(!items->isVisible());
        // Offscreen popup activation can leave its host window without keyboard focus.
        combo->window()->activateWindow();
        QTRY_VERIFY(combo->window()->isActiveWindow());
    }

    void chooseUnavailableValue(IOptionPage &page, ComboBox *combo, const QVariant &value) {
        const auto name = combo->itemText(combo->findData(value));
        QVERIFY(!name.isEmpty());
        bool warned = false;
        QTimer dismiss;
        dismiss.setInterval(10);
        QObject::connect(&dismiss, &QTimer::timeout, &page, [&] {
            auto *warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!warning)
                return;
            dismiss.stop();
            const auto closeOnFailure = qScopeGuard([&] {
                if (warning->isVisible())
                    warning->reject();
            });
            QCOMPARE(warning->icon(), QMessageBox::Warning);
            QVERIFY(warning->text().contains(name));
            auto *button = warning->button(QMessageBox::Ok);
            QVERIFY(button);
            QTest::mouseClick(button, Qt::LeftButton);
            warned = true;
        });
        dismiss.start();
        chooseValue(page, combo, value, false);
        dismiss.stop();
        QVERIFY(warned);
    }

    /// A MIDI system whose port enumeration the test drives.
    class PortPollingSystem final : public MidiSystem {
    public:
        using MidiSystem::MidiSystem;

        /// Makes the polls fail the way a backend error does.
        void failPolls(bool fail) {
            m_failPolls = fail;
        }

        QStringList polledNames;

    protected:
        std::optional<QStringList> enumeratePorts() override {
            if (m_failPolls)
                return std::nullopt;
            return polledNames;
        }

    private:
        bool m_failPolls = false;
    };
}

void ApplicationGuiTests::audioDeviceChoicesApplyThroughThePage_data() {
    QTest::addColumn<bool>("defaultDeviceAvailable");
    QTest::newRow("default-output") << true;
    QTest::newRow("named-outputs-only") << false;
}

void ApplicationGuiTests::audioDeviceChoicesApplyThroughThePage() {
    QFETCH(bool, defaultDeviceAvailable);
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    auto *output = AudioSystem::outputSystem();
    auto *deviceContext = output->outputContext();
    auto *manager = deviceContext->driverManager();
    const auto previousDriver =
        deviceContext->driver() ? deviceContext->driver()->name() : QString();
    const auto previousDevice =
        deviceContext->device() ? deviceContext->device()->name() : QString();
    const bool previousDeviceAvailable = deviceContext->device() != nullptr;
    const auto previousBuffer = deviceContext->adoptedBufferSize();
    const auto previousRate = deviceContext->adoptedSampleRate();
    const bool previousMixerOpen = deviceContext->controlMixer()->isOpen();
    auto driver = std::make_unique<FixtureAudioDriver>(defaultDeviceAvailable);
    const auto restore = qScopeGuard([&] {
        const auto removeDriver = qScopeGuard([&] {
            if (manager->driver(driver->name()) == driver.get())
                QVERIFY(manager->removeDriver(driver.get()));
        });
        deviceContext->setDriver({});
        deviceContext->setAdoptedBufferSize(previousBuffer);
        deviceContext->setAdoptedSampleRate(previousRate);
        if (!previousDriver.isEmpty()) {
            const bool restored = deviceContext->setDriver(
                previousDriver, talcs::OutputContext::DO_DoNotChangeAdoptedSpec);
            // An initialized driver can have no available output device.
            if (previousDeviceAvailable) {
                QVERIFY(restored);
                QVERIFY(deviceContext->setDevice(previousDevice,
                                                 talcs::OutputContext::DO_DoNotChangeAdoptedSpec));
            }
        }
        if (auto *device = deviceContext->device()) {
            device->stop();
            device->close();
        }
        QVERIFY(runtime.settings().updateAudio({}, original.get().audio));
        // Restoring an uninitialized device format can reopen its mixer at zero sample rate.
        if (!previousMixerOpen)
            deviceContext->controlMixer()->close();
        QCOMPARE(deviceContext->controlMixer()->isOpen(), previousMixerOpen);
    });
    QVERIFY(manager->addAudioDriver(driver.get()));
    const auto before = runtime.documentVersion();
    const auto *undo = historyManager->nextUndoEntry();
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Audio);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<AudioPage *>();
        QVERIFY(page);
        auto *drivers = page->findChild<ComboBox *>("audioDriver");
        auto *devices = page->findChild<ComboBox *>("audioDevice");
        auto *buffer = page->findChild<ComboBox *>("audioBufferSize");
        auto *rate = page->findChild<ComboBox *>("audioSampleRate");
        auto *controlPanel = page->findChild<QPushButton *>("audioDeviceControlPanel");
        QVERIFY(drivers && devices && buffer && rate && controlPanel);
        const auto beforeDriver = runtime.settings().getSettings();
        QVERIFY(beforeDriver);
        driver->available = false;
        chooseUnavailableValue(*page, drivers, driver->name());
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!deviceContext->driver());
        QVERIFY(drivers->currentData().isNull());
        QVERIFY(!devices->isEnabled() && !buffer->isEnabled() && !rate->isEnabled());
        QVERIFY(!controlPanel->isEnabled());
        const auto afterDriverFailure = runtime.settings().getSettings();
        QVERIFY(afterDriverFailure);
        QCOMPARE(afterDriverFailure.get().audio, beforeDriver.get().audio);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        driver->available = true;
        chooseValue(*page, drivers, driver->name());
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->driver(), driver.get());
        QVERIFY(deviceContext->device() && deviceContext->device()->isOpen());
        QVERIFY(devices->isEnabled() && buffer->isEnabled() && rate->isEnabled());
        QCOMPARE(devices->currentData().toString(),
                 defaultDeviceAvailable ? QString{} : QStringLiteral("Output A"));
        if (defaultDeviceAvailable) {
            chooseValue(*page, devices, QStringLiteral("Output B"));
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(deviceContext->device()->name(), QStringLiteral("Output B"));
            QVERIFY(!AudioSettings::deviceName().isEmpty());
            chooseValue(*page, devices, QString{});
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(deviceContext->device()->name(), QStringLiteral("Output A"));
            QVERIFY(AudioSettings::deviceName().isEmpty());
            emit driver->deviceChanged();
            QTRY_COMPARE(devices->currentData().toString(), QString{});
        }
        auto *previousOutput = deviceContext->device();
        const auto previousChoice = devices->currentData();
        const auto beforeDevice = runtime.settings().getSettings();
        QVERIFY(beforeDevice);
        driver->unavailableDevice = QStringLiteral("Output B");
        chooseUnavailableValue(*page, devices, driver->unavailableDevice);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->device(), previousOutput);
        QCOMPARE(devices->currentData(), previousChoice);
        const auto afterDeviceFailure = runtime.settings().getSettings();
        QVERIFY(afterDeviceFailure);
        QCOMPARE(afterDeviceFailure.get().audio, beforeDevice.get().audio);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        driver->unavailableDevice.clear();
        chooseValue(*page, devices, QStringLiteral("Output B"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->device()->name(), QStringLiteral("Output B"));
        chooseValue(*page, buffer, QVariant::fromValue(qint64(256)));
        if (QTest::currentTestFailed())
            return;
        chooseValue(*page, rate, 44100.0);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->adoptedBufferSize(), qint64(256));
        QCOMPARE(deviceContext->adoptedSampleRate(), 44100.0);
        driver->availableDevices.append(QStringLiteral("Output C"));
        emit driver->deviceChanged();
        QTRY_VERIFY(devices->findData(QStringLiteral("Output C")) >= 0);
        QCOMPARE(devices->currentData().toString(), QStringLiteral("Output B"));
        QCOMPARE(buffer->currentData().value<qint64>(), qint64(256));
        QCOMPARE(rate->currentData().toDouble(), 44100.0);
        QVERIFY(controlPanel->isEnabled());
        page->ensureWidgetVisible(controlPanel);
        QTest::mouseClick(controlPanel, Qt::LeftButton);
        auto *selected = dynamic_cast<FixtureAudioDevice *>(deviceContext->device());
        QVERIFY(selected);
        QCOMPARE(selected->controlPanelRequests, 1);
        QCOMPARE(AudioSettings::driverName(), driver->name());
        QCOMPARE(AudioSettings::deviceName(), QStringLiteral("Output B"));
        QCOMPARE(AudioSettings::adoptedBufferSize(), qint64(256));
        QCOMPARE(AudioSettings::adoptedSampleRate(), 44100.0);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
    }
    AppOptions reopened;
    QCOMPARE(reopened.audio()->obj.value("driverName").toString(), driver->name());
    QCOMPARE(reopened.audio()->obj.value("deviceName").toString(), QStringLiteral("Output B"));
    QCOMPARE(reopened.audio()->obj.value("adoptedBufferSize").toInteger(), qint64(256));
    QCOMPARE(reopened.audio()->obj.value("adoptedSampleRate").toDouble(), 44100.0);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
}

void ApplicationGuiTests::audioSettingsSaveFailureRestoresRuntimeAndAllowsRetry() {
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    auto *output = AudioSystem::outputSystem()->outputContext();
    auto *mixer = output->controlMixer();
    const auto gain = mixer->gain();
    const auto pan = mixer->pan();
    const auto mode = output->hotPlugNotificationMode();
    const auto restore = qScopeGuard([&] {
        mixer->setGain(gain);
        mixer->setPan(pan);
        output->setHotPlugNotificationMode(mode);
        QVERIFY(runtime.settings().updateAudio({}, original.get().audio));
    });
    const auto config = appOptions->configPath();
    TestSupport::FileWriteBlocker writeFailure(config);
    QVERIFY(writeFailure.block());
    const auto before = runtime.documentVersion();
    const auto *undo = historyManager->nextUndoEntry();
    Automation::AudioDeviceSettingsPatchDto patch;
    patch.gain = gain == 0.375f ? 0.625 : 0.375;
    patch.pan = pan == -0.25f ? 0.25 : -0.25;
    patch.hotPlugNotificationMode = mode == talcs::OutputContext::None ? talcs::OutputContext::Omni
                                                                       : talcs::OutputContext::None;
    const auto failed = runtime.settings().updateAudioDevice({}, patch);
    QVERIFY(!failed);
    QCOMPARE(failed.getError().code, Automation::AutomationErrorCode::HostCapabilityUnavailable);
    const auto rolledBack = runtime.settings().getSettings();
    QVERIFY(rolledBack);
    QCOMPARE(rolledBack.get().audio, original.get().audio);
    QCOMPARE(mixer->gain(), gain);
    QCOMPARE(mixer->pan(), pan);
    QCOMPARE(output->hotPlugNotificationMode(), mode);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QVERIFY(QDir(config).isEmpty());
    QVERIFY(writeFailure.restore());

    const auto retried = runtime.settings().updateAudioDevice({}, patch);
    QVERIFY2(retried, qPrintable(retried ? QString() : retried.getError().message));
    QVERIFY(retried.get().changed);
    QCOMPARE(mixer->gain(), static_cast<float>(*patch.gain));
    QCOMPARE(mixer->pan(), static_cast<float>(*patch.pan));
    QCOMPARE(
        output->hotPlugNotificationMode(),
        static_cast<talcs::OutputContext::HotPlugNotificationMode>(*patch.hotPlugNotificationMode));
    AppOptions stored;
    QCOMPARE(stored.audio()->obj.value("deviceGain").toDouble(), *patch.gain);
    QCOMPARE(stored.audio()->obj.value("devicePan").toDouble(), *patch.pan);
    QCOMPARE(stored.audio()->obj.value("hotPlugNotificationMode").toInt(),
             *patch.hotPlugNotificationMode);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
}

void ApplicationGuiTests::audioPageInputsPersistWithoutPlayback() {
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    auto *output = AudioSystem::outputSystem();
    auto *outputContext = output->outputContext();
    QVERIFY(!output->isReady());
    auto *mixer = outputContext->controlMixer();
    const auto originalGain = mixer->gain();
    const auto originalPan = mixer->pan();
    const auto originalReadAhead = output->fileBufferingReadAheadSize();
    const auto originalHotPlug = outputContext->hotPlugNotificationMode();
    const auto restore = qScopeGuard([&] {
        mixer->setGain(originalGain);
        mixer->setPan(originalPan);
        output->setFileBufferingReadAheadSize(originalReadAhead);
        output->setHotPlugNotificationMode(originalHotPlug);
        QVERIFY(runtime.settings().updateAudio({}, original.get().audio));
    });
    const auto before = runtime.documentVersion();
    const auto *beforeUndo = historyManager->nextUndoEntry();
    const auto readAhead = originalReadAhead == 4096 ? 8192 : 4096;
    const auto playhead = original.get().audio.playheadBehavior == 1 ? 2 : 1;
    QSignalSpy readAheadChanged(output, &AbstractOutputSystem::fileBufferingReadAheadSizeChanged);
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Audio);
        if (QTest::currentTestFailed())
            return;
        auto *page = panel.findChild<AudioPage *>();
        QVERIFY(page);
        auto *device = page->findChild<ComboBox *>("audioDevice");
        auto *buffer = page->findChild<ComboBox *>("audioBufferSize");
        auto *rate = page->findChild<ComboBox *>("audioSampleRate");
        auto *test = page->findChild<QPushButton *>("audioDeviceTest");
        auto *controlPanel = page->findChild<QPushButton *>("audioDeviceControlPanel");
        QVERIFY(device && buffer && rate && test && controlPanel);
        QVERIFY(!test->isEnabled());
        if (!outputContext->driver()) {
            QCOMPARE(device->count(), 0);
            QCOMPARE(buffer->count(), 0);
            QCOMPARE(rate->count(), 0);
            QVERIFY(!device->isEnabled());
            QVERIFY(!buffer->isEnabled());
            QVERIFY(!rate->isEnabled());
            QVERIFY(!controlPanel->isEnabled());
            auto *driver = page->findChild<ComboBox *>("audioDriver");
            QVERIFY(driver && driver->isEnabled());
        }
        auto *gain = page->findChild<SVS::ExpressionDoubleSpinBox *>("audioDeviceGain");
        auto *gainSlider = page->findChild<SVS::SeekBar *>("audioDeviceGainSlider");
        auto *pan = page->findChild<SVS::ExpressionSpinBox *>("audioDevicePan");
        auto *panSlider = page->findChild<SVS::SeekBar *>("audioDevicePanSlider");
        auto *hotPlug = page->findChild<ComboBox *>("audioHotPlugMode");
        auto *playheadChoice = page->findChild<ComboBox *>("audioPlayheadBehavior");
        auto *fileBuffer = page->findChild<SVS::ExpressionSpinBox *>("audioFileReadAhead");
        QVERIFY(gain && gainSlider && pan && panSlider && hotPlug && playheadChoice && fileBuffer);
        enterNumber(*page, gain, QLocale().toString(-6.0));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(gain->value(), -6.0);
        QVERIFY(std::abs(gainSlider->displayValue() + 6.0) < 1e-4);
        QVERIFY(std::abs(mixer->gain() - 0.50118723f) < 1e-6f);
        page->ensureWidgetVisible(gainSlider);
        gainSlider->setFocus();
        QTRY_VERIFY(gainSlider->hasFocus());
        QTest::keyClick(gainSlider, Qt::Key_End);
        QTRY_COMPARE(gain->value(), 6.0);
        QVERIFY(std::abs(gainSlider->displayValue() - 6.0) < 1e-4);
        QVERIFY(std::abs(mixer->gain() - 1.9952623f) < 1e-6f);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
        enterNumber(*page, gain, QLocale().toString(-6.0));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(gain->value(), -6.0);
        QVERIFY(std::abs(mixer->gain() - 0.50118723f) < 1e-6f);
        enterNumber(*page, pan, QStringLiteral("25"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(panSlider->value(), 25.0);
        QCOMPARE(mixer->pan(), 0.25f);
        {
            auto *theme = ThemeManager::instance();
            const auto originalTheme = theme->currentThemeId();
            const auto restoreTheme =
                qScopeGuard([&] { QVERIFY(theme->applyTheme(originalTheme)); });
            for (const auto &id : {QStringLiteral("lite-light"), QStringLiteral("lite-dark")}) {
                QVERIFY(theme->applyTheme(id));
                // QSS serializes theme colors to 8-bit RGBA.
                QTRY_COMPARE(gainSlider->property("trackInactiveColor").value<QColor>().rgba(),
                             theme->semanticColor(QStringLiteral("slider.track.inactive")).rgba());
                QCOMPARE(gain->value(), -6.0);
                QCOMPARE(panSlider->value(), 25.0);
                QCOMPARE(mixer->pan(), 0.25f);
                QCOMPARE(runtime.documentVersion(), before);
            }
        }
        page->ensureWidgetVisible(panSlider);
        QTest::mouseClick(panSlider, Qt::LeftButton, Qt::NoModifier,
                          QPoint(panSlider->width() * 5 / 8, panSlider->height() / 2));
        panSlider->setFocus();
        QTRY_VERIFY(panSlider->hasFocus());
        QTest::keyClick(panSlider, Qt::Key_Right);
        QCOMPARE(pan->value(), 26);
        QCOMPARE(mixer->pan(), 0.26f);
        chooseValue(*page, hotPlug, talcs::OutputContext::None);
        chooseValue(*page, playheadChoice, playhead);
        enterNumber(*page, fileBuffer, QString::number(readAhead));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(output->fileBufferingReadAheadSize(), originalReadAhead);
        QVERIFY(readAheadChanged.isEmpty());
        panel.close();
    }
    QCOMPARE(output->fileBufferingReadAheadSize(), qint64(readAhead));
    QCOMPARE(outputContext->hotPlugNotificationMode(), talcs::OutputContext::None);
    QCOMPARE(readAheadChanged.count(), 1);
    const auto applied = runtime.settings().getSettings();
    QVERIFY(applied);
    QVERIFY(std::abs(applied.get().audio.deviceGain - 0.50118723) < 1e-6);
    QVERIFY(std::abs(applied.get().audio.devicePan - 0.26) < 1e-6);
    QCOMPARE(applied.get().audio.fileBufferingReadAheadSize, qint64(readAhead));
    QCOMPARE(applied.get().audio.playheadBehavior, playhead);
    {
        AppOptions stored;
        const auto &audio = stored.audio()->obj;
        QVERIFY(std::abs(audio.value("deviceGain").toDouble() - 0.50118723) < 1e-6);
        QVERIFY(std::abs(audio.value("devicePan").toDouble() - 0.26) < 1e-6);
        QCOMPARE(audio.value("fileBufferingReadAheadSize").toInteger(), qint64(readAhead));
        QCOMPARE(audio.value("playheadBehavior").toInt(), playhead);
        QCOMPARE(audio.value("hotPlugNotificationMode").toInt(), int(talcs::OutputContext::None));
    }
    {
        AppOptionsDialog reopened;
        openOptionsPage(reopened, AppOptionsGlobal::Audio);
        if (QTest::currentTestFailed())
            return;
        auto *gain = reopened.findChild<SVS::ExpressionDoubleSpinBox *>("audioDeviceGain");
        auto *pan = reopened.findChild<SVS::ExpressionSpinBox *>("audioDevicePan");
        auto *buffer = reopened.findChild<SVS::ExpressionSpinBox *>("audioFileReadAhead");
        auto *behavior = reopened.findChild<ComboBox *>("audioPlayheadBehavior");
        QVERIFY(gain && pan && buffer && behavior);
        QCOMPARE(gain->value(), -6.0);
        QCOMPARE(pan->value(), 26);
        QCOMPARE(buffer->value(), readAhead);
        QCOMPARE(behavior->currentData().toInt(), playhead);
    }
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
    QVERIFY(!output->isReady());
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
        auto *sineTile = page->findChild<QToolButton *>("midiWaveSine");
        auto *squareTile = page->findChild<QToolButton *>("midiWaveSquare");
        auto *amplitude = page->findChild<SVS::ExpressionDoubleSpinBox *>("midiAmplitude");
        auto *attack = page->findChild<SVS::ExpressionSpinBox *>("midiAttack");
        auto *decay = page->findChild<SVS::ExpressionSpinBox *>("midiDecay");
        auto *sustain = page->findChild<SVS::ExpressionSpinBox *>("midiSustain");
        auto *release = page->findChild<SVS::ExpressionSpinBox *>("midiRelease");
        auto *envelope = page->findChild<EnvelopeCurveView *>("midiEnvelopeView");
        auto *helper = page->findChild<SettingPageSynthHelper *>();
        QVERIFY(sineTile && squareTile && amplitude && attack && decay && sustain && release &&
                envelope && helper);

        // The waveform tiles are exclusive and drive the live preview chain.
        page->ensureWidgetVisible(squareTile);
        QCoreApplication::processEvents();
        QTest::mouseClick(squareTile, Qt::LeftButton);
        QVERIFY(squareTile->isChecked());
        QVERIFY(!sineTile->isChecked());
        QCOMPARE(helper->m_cachedGenerator, int(talcs::NoteSynthesizer::Square));

        enterNumber(*page, amplitude, QLocale().toString(-12.0));
        enterNumber(*page, attack, QStringLiteral("15"));
        enterNumber(*page, decay, QStringLiteral("250"));
        enterNumber(*page, sustain, QStringLiteral("35"));
        enterNumber(*page, release, QStringLiteral("25"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(amplitude->value(), -12.0);
        QCOMPARE(attack->value(), 15);
        QCOMPARE(decay->value(), 250);
        QCOMPARE(sustain->value(), 35);
        QCOMPARE(release->value(), 25);
        QVERIFY(std::abs(helper->m_testMixer.gain() - 0.25118864f) < 1e-6f);
        QCOMPARE(helper->m_testSynthesizer.decayRatio(), 0.35);
        // The curve shows the values the boxes carry.
        QCOMPARE(envelope->attack(), 15);
        QCOMPARE(envelope->decay(), 250);
        QCOMPARE(envelope->sustain(), 0.35);
        QCOMPARE(envelope->release(), 25);

        // Dragging the sustain node edits the same value as the box.
        page->ensureWidgetVisible(envelope);
        QCoreApplication::processEvents();
        const auto sustainNode = envelope->handlePosition(EnvelopeCurveView::Handle::DecaySustain);
        QVERIFY(!sustainNode.isNull());
        const auto raisedNode = sustainNode - QPointF(0, 20);
        QTest::mousePress(envelope, Qt::LeftButton, {}, sustainNode.toPoint());
        QTest::mouseMove(envelope, raisedNode.toPoint());
        QTest::mouseRelease(envelope, Qt::LeftButton, {}, raisedNode.toPoint());
        QVERIFY(sustain->value() > 35);
        QCOMPARE(envelope->sustain(), sustain->value() / 100.0);
        QCOMPARE(decay->value(), 250);

        // The box drives the curve back to the typed value.
        enterNumber(*page, sustain, QStringLiteral("35"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(sustain->value(), 35);
        QCOMPARE(envelope->sustain(), 0.35);

        // The page's keyboard is a C2-C6 bed of fixed 20px white keys, wired to
        // the live preview chain rather than the persisted MIDI system.
        auto *keyboard = page->findChild<HorizontalPianoKeyboardView *>();
        auto *keyboardScroll = page->findChild<QScrollArea *>("midiPreviewKeyboardScroll");
        QVERIFY(keyboard);
        QVERIFY(keyboardScroll);
        QVERIFY(keyboardScroll->isAncestorOf(keyboard));
        QCOMPARE(keyboard->sizeHint(), QSize(580, 64));
        page->ensureWidgetVisible(keyboard);
        QCoreApplication::processEvents();
        PreviewNoteReceipt receipt(helper->m_previewMidiIntegrator);
        // C4 is white key 14 of the bed.
        QTest::mouseClick(keyboard, Qt::LeftButton, Qt::NoModifier, QPoint(14 * 20 + 10, 48));
        QCOMPARE(receipt.events, (QList<PreviewNoteEvent>{
                                     {60, true },
                                     {60, false}
        }));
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
        QTRY_VERIFY(keyboard->isKeyHeld(64));
        midiIntegrator->messageCallback(talcs::MidiMessage::allNotesOff(1));
        QTRY_VERIFY(!keyboard->isKeyHeld(64));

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
        panel.close();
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
        auto *squareTile = page->findChild<QToolButton *>("midiWaveSquare");
        auto *triangleTile = page->findChild<QToolButton *>("midiWaveTriangle");
        auto *amplitude = page->findChild<SVS::ExpressionDoubleSpinBox *>("midiAmplitude");
        auto *attack = page->findChild<SVS::ExpressionSpinBox *>("midiAttack");
        auto *decay = page->findChild<SVS::ExpressionSpinBox *>("midiDecay");
        auto *sustain = page->findChild<SVS::ExpressionSpinBox *>("midiSustain");
        auto *release = page->findChild<SVS::ExpressionSpinBox *>("midiRelease");
        auto *reset = page->findChild<QPushButton *>("midiSynthReset");
        auto *helper = page->findChild<SettingPageSynthHelper *>();
        QVERIFY(squareTile && triangleTile && amplitude && attack && decay && sustain && release &&
                reset && helper);
        QVERIFY(squareTile->isChecked());
        QCOMPARE(attack->value(), 15);
        QCOMPARE(sustain->value(), 35);

        // Restoring the defaults covers the waveform, the amplitude and the
        // envelope, and closing the page persists them.
        QTest::mouseClick(reset, Qt::LeftButton);
        QVERIFY(triangleTile->isChecked());
        QCOMPARE(amplitude->value(), -9.0);
        QCOMPARE(attack->value(), 10);
        QCOMPARE(decay->value(), 1000);
        QCOMPARE(sustain->value(), 50);
        QCOMPARE(release->value(), 50);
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
    EnvelopeCurveView view;
    view.setDefaults(10, 1000, 0.5, 50);
    view.setAttack(20);
    view.setDecay(400);
    view.setSustain(0.5);
    view.setRelease(40);
    view.resize(600, 160);

    const auto drag = [&view](const EnvelopeCurveView::Handle handle, const QPointF &offset) {
        const auto from = view.handlePosition(handle);
        const auto to = from + offset;
        QTest::mousePress(&view, Qt::LeftButton, {}, from.toPoint());
        QTest::mouseMove(&view, to.toPoint());
        QTest::mouseRelease(&view, Qt::LeftButton, {}, to.toPoint());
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
    QTest::mouseDClick(&view, Qt::LeftButton, {},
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
    view.resize(600, 160);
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
    PortPollingSystem system;
    // Neither port can be opened: the names do not match any real device, and
    // a system without MIDI hardware cannot open them at all.
    system.polledNames = {QStringLiteral("Missing Port A"), QStringLiteral("Missing Port B")};
    QSignalSpy deviceChanged(&system, &MidiSystem::deviceChanged);
    system.refreshDevices();
    // Every port is tried, so a busy first port does not leave MIDI dead while
    // another device would have worked.
    QCOMPARE(deviceChanged.count(), 2);
    QVERIFY(system.deviceId().isEmpty());
    QVERIFY(!system.isDeviceReady());
}

void ApplicationGuiTests::midiPollFailureKeepsTheKnownPorts() {
    PortPollingSystem system;
    QSignalSpy devicesChanged(&system, &MidiSystem::devicesChanged);
    system.polledNames = {QStringLiteral("Unavailable Port")};
    system.refreshDevices();
    QCOMPARE(system.ports().ids().size(), 1);
    QCOMPARE(devicesChanged.count(), 1);

    // A failed poll reports nothing, which is not the same as reporting that
    // no port exists: the device a performer plays must stay open.
    system.failPolls(true);
    system.refreshDevices();
    QCOMPARE(system.ports().ids().size(), 1);
    QCOMPARE(devicesChanged.count(), 1);

    // The next poll that works publishes what it found.
    system.failPolls(false);
    system.polledNames = {QStringLiteral("Another Port")};
    system.refreshDevices();
    QCOMPARE(system.ports().ids().size(), 1);
    QCOMPARE(MidiPortList::nameOf(system.ports().ids().at(0)), QStringLiteral("Another Port"));
    QCOMPARE(devicesChanged.count(), 2);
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
