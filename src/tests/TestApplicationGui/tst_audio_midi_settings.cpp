#include "tst_application_gui.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/FixtureAudioDriver.h"
#include "../TestSupport/QuickItems.h"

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
#include "UI/Controls/PianoKeyboardItem.h"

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
#include <QLocale>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QFile>
#include <QDir>
#include <QtTest/QTest>
#include <QTimer>
#include <QTouchEvent>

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



    void chooseValue(AppOptionsDialog &panel, QQuickItem *choice, const QVariant &value) {
        QVERIFY(choice);
        TestSupport::chooseSetting(panel, choice, TestSupport::settingIndex(choice, value));
        QCOMPARE(choice->property("selectedValue"), value);
    }

    void chooseUnavailableValue(AppOptionsDialog &panel, QQuickItem *choice, const QVariant &value) {
        const int index = TestSupport::settingIndex(choice, value);
        QVERIFY(index >= 0);
        QString name;
        QVERIFY(QMetaObject::invokeMethod(choice, "textAt", Q_RETURN_ARG(QString, name), Q_ARG(int, index)));
        QVERIFY(!name.isEmpty());
        TestSupport::chooseSetting(panel, choice, index);
        auto *active = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsContent1"));
        QVERIFY(active);
        auto *warning = active->findChild<QObject *>(QStringLiteral("settingsErrorDialog"));
        QVERIFY(warning);
        QTRY_VERIFY(warning->property("visible").toBool());
        auto *label = warning->property("contentItem").value<QQuickItem *>();
        QVERIFY(label && label->property("text").toString().contains(name));
        QTest::keyClick(&panel, Qt::Key_Escape);
        QTRY_VERIFY(!warning->property("visible").toBool());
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
        auto *drivers = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDriver"));
        auto *devices = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDevice"));
        auto *buffer = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioBufferSize"));
        auto *rate = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioSampleRate"));
        auto *controlPanel = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDeviceControlPanel"));
        QVERIFY(drivers && devices && buffer && rate && controlPanel);
        const auto beforeDriver = runtime.settings().getSettings();
        QVERIFY(beforeDriver);
        driver->available = false;
        chooseUnavailableValue(panel, drivers, driver->name());
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!deviceContext->driver());
        QVERIFY(drivers->property("selectedValue").isNull());
        QVERIFY(!devices->isEnabled() && !buffer->isEnabled() && !rate->isEnabled());
        QVERIFY(!controlPanel->isEnabled());
        const auto afterDriverFailure = runtime.settings().getSettings();
        QVERIFY(afterDriverFailure);
        QCOMPARE(afterDriverFailure.get().audio, beforeDriver.get().audio);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        driver->available = true;
        chooseValue(panel, drivers, driver->name());
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->driver(), driver.get());
        QVERIFY(deviceContext->device() && deviceContext->device()->isOpen());
        QVERIFY(devices->isEnabled() && buffer->isEnabled() && rate->isEnabled());
        QCOMPARE(devices->property("selectedValue").toString(),
                 defaultDeviceAvailable ? QString{} : QStringLiteral("Output A"));
        if (defaultDeviceAvailable) {
            chooseValue(panel, devices, QStringLiteral("Output B"));
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(deviceContext->device()->name(), QStringLiteral("Output B"));
            QVERIFY(!AudioSettings::deviceName().isEmpty());
            chooseValue(panel, devices, QString{});
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(deviceContext->device()->name(), QStringLiteral("Output A"));
            QVERIFY(AudioSettings::deviceName().isEmpty());
            emit driver->deviceChanged();
            QTRY_COMPARE(devices->property("selectedValue").toString(), QString{});
        }
        auto *previousOutput = deviceContext->device();
        const auto previousChoice = devices->property("selectedValue");
        const auto beforeDevice = runtime.settings().getSettings();
        QVERIFY(beforeDevice);
        driver->unavailableDevice = QStringLiteral("Output B");
        chooseUnavailableValue(panel, devices, driver->unavailableDevice);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->device(), previousOutput);
        QCOMPARE(devices->property("selectedValue"), previousChoice);
        const auto afterDeviceFailure = runtime.settings().getSettings();
        QVERIFY(afterDeviceFailure);
        QCOMPARE(afterDeviceFailure.get().audio, beforeDevice.get().audio);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        driver->unavailableDevice.clear();
        chooseValue(panel, devices, QStringLiteral("Output B"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->device()->name(), QStringLiteral("Output B"));
        chooseValue(panel, buffer, QVariant::fromValue(qint64(256)));
        if (QTest::currentTestFailed())
            return;
        chooseValue(panel, rate, 44100.0);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->adoptedBufferSize(), qint64(256));
        QCOMPARE(deviceContext->adoptedSampleRate(), 44100.0);
        driver->availableDevices.append(QStringLiteral("Output C"));
        emit driver->deviceChanged();
        QTRY_VERIFY(TestSupport::settingIndex(devices, QStringLiteral("Output C")) >= 0);
        QCOMPARE(devices->property("selectedValue").toString(), QStringLiteral("Output B"));
        QCOMPARE(buffer->property("selectedValue").value<qint64>(), qint64(256));
        QCOMPARE(rate->property("selectedValue").toDouble(), 44100.0);
        QVERIFY(controlPanel->isEnabled());
        TestSupport::clickSetting(panel, controlPanel);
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
    constexpr auto steppedPan = 0.26f;
    QSignalSpy readAheadChanged(output, &AbstractOutputSystem::fileBufferingReadAheadSizeChanged);
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Audio);
        if (QTest::currentTestFailed())
            return;
        auto *device = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDevice"));
        auto *buffer = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioBufferSize"));
        auto *rate = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioSampleRate"));
        auto *test = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDeviceTest"));
        auto *controlPanel = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDeviceControlPanel"));
        QVERIFY(device && buffer && rate && test && controlPanel);
        QVERIFY(!test->isEnabled());
        if (!outputContext->driver()) {
            QCOMPARE(device->property("count").toInt(), 0);
            QCOMPARE(buffer->property("count").toInt(), 0);
            QCOMPARE(rate->property("count").toInt(), 0);
            QVERIFY(!device->isEnabled());
            QVERIFY(!buffer->isEnabled());
            QVERIFY(!rate->isEnabled());
            QVERIFY(!controlPanel->isEnabled());
            auto *driver = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDriver"));
            QVERIFY(driver && driver->isEnabled());
        }
        auto *gain = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDeviceGain"));
        auto *gainSlider = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDeviceGainSlider"));
        auto *pan = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDevicePan"));
        auto *panSlider = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioDevicePanSlider"));
        auto *hotPlug = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioHotPlugMode"));
        auto *playheadChoice = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioPlayheadBehavior"));
        auto *fileBuffer = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("audioFileReadAhead"));
        QVERIFY(gain && gainSlider && pan && panSlider && hotPlug && playheadChoice && fileBuffer);
        TestSupport::enterSettingText(panel, gain->property("contentItem").value<QQuickItem *>(), QLocale().toString(-6.0));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(gain->property("numericValue").toDouble(), -6.0);
        QVERIFY(std::abs(gainSlider->property("displayValue").toDouble() + 6.0) < 1e-4);
        QVERIFY(std::abs(mixer->gain() - 0.50118723f) < 1e-6f);
        gainSlider->forceActiveFocus();
        QVERIFY(gainSlider->hasActiveFocus());
        QTest::keyClick(&panel, Qt::Key_End);
        QCOMPARE(gain->property("numericValue").toDouble(), 6.0);
        QVERIFY(std::abs(gainSlider->property("displayValue").toDouble() - 6.0) < 1e-4);
        QVERIFY(std::abs(mixer->gain() - 1.9952623f) < 1e-6f);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
        TestSupport::enterSettingText(panel, gain->property("contentItem").value<QQuickItem *>(), QLocale().toString(-6.0));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(gain->property("numericValue").toDouble(), -6.0);
        QVERIFY(std::abs(mixer->gain() - 0.50118723f) < 1e-6f);
        TestSupport::enterSettingText(panel, pan->property("contentItem").value<QQuickItem *>(), QStringLiteral("25"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(panSlider->property("value").toDouble(), 25.0);
        QCOMPARE(mixer->pan(), 0.25f);
        {
            auto *theme = ThemeManager::instance();
            const auto originalTheme = theme->currentThemeId();
            const auto restoreTheme =
                qScopeGuard([&] { QVERIFY(theme->applyTheme(originalTheme)); });
            for (const auto &id : {QStringLiteral("lite-light"), QStringLiteral("lite-dark")}) {
                QVERIFY(theme->applyTheme(id));
                // QSS serializes theme colors to 8-bit RGBA.
                QCOMPARE(gainSlider->property("trackInactiveColor").value<QColor>().rgba(),
                         theme->semanticColor(QStringLiteral("slider.track.inactive")).rgba());
                QCOMPARE(gain->property("numericValue").toDouble(), -6.0);
                QCOMPARE(panSlider->property("value").toDouble(), 25.0);
                QCOMPARE(mixer->pan(), 0.25f);
                QCOMPARE(runtime.documentVersion(), before);
            }
        }
        TestSupport::revealSetting(panel, panSlider);
        const auto pointAt = [&](qreal x) {
            return panSlider->mapToScene({x, panSlider->height() / 2}).toPoint();
        };
        const auto thumb = pointAt(panSlider->width() * 5 / 8);
        const auto right = pointAt(panSlider->width() - 3);
        QTest::mouseClick(&panel, Qt::RightButton, {}, right);
        QCOMPARE(pan->property("numericValue").toInt(), 25);
        const auto storedPan = [&] { return AudioSettings::devicePan(); };
        QCOMPARE(storedPan(), 0.25);
        QTest::mousePress(&panel, Qt::LeftButton, {}, thumb);
        auto release = qScopeGuard([&] { QTest::mouseRelease(&panel, Qt::LeftButton, {}, right); });
        QTest::mouseMove(&panel, right);
        QTRY_COMPARE(pan->property("numericValue").toInt(), 100);
        QCOMPARE(mixer->pan(), 1.0f);
        QCOMPARE(storedPan(), 0.25);
        QTest::mouseRelease(&panel, Qt::LeftButton, {}, right);
        release.dismiss();
        QCOMPARE(storedPan(), 1.0);
        QVERIFY(panSlider->hasActiveFocus());
        QTest::keyClick(&panel, Qt::Key_Right);
        QCOMPARE(storedPan(), 1.0);
        QTest::mouseDClick(&panel, Qt::LeftButton, {}, right);
        QCOMPARE(storedPan(), 0.0);
        QTest::keyClick(&panel, Qt::Key_PageUp);
        // The settings persist the mixer's float value as a double.
        QCOMPARE_EQ(storedPan(), static_cast<double>(0.1f));
        QTest::keyClick(&panel, Qt::Key_Home);
        QCOMPARE(storedPan(), -1.0);
        QTest::keyClick(&panel, Qt::Key_Space);
        QCOMPARE(storedPan(), 0.0);

        TestSupport::enterSettingText(panel, pan->property("contentItem").value<QQuickItem *>(),
                                      QStringLiteral("25"));
        if (QTest::currentTestFailed())
            return;
        panSlider->forceActiveFocus();
        QTest::keyClick(&panel, Qt::Key_Right);
        QCOMPARE(pan->property("numericValue").toInt(), 26);
        QCOMPARE_EQ(mixer->pan(), steppedPan);
        chooseValue(panel, hotPlug, int(talcs::OutputContext::None));
        chooseValue(panel, playheadChoice, playhead);
        TestSupport::enterSettingText(panel, fileBuffer->property("contentItem").value<QQuickItem *>(), QString::number(readAhead));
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
    QCOMPARE_EQ(applied.get().audio.devicePan, static_cast<double>(steppedPan));
    QCOMPARE(applied.get().audio.fileBufferingReadAheadSize, qint64(readAhead));
    QCOMPARE(applied.get().audio.playheadBehavior, playhead);
    {
        AppOptions stored;
        const auto &audio = stored.audio()->obj;
        QVERIFY(std::abs(audio.value("deviceGain").toDouble() - 0.50118723) < 1e-6);
        QCOMPARE_EQ(audio.value("devicePan").toDouble(), static_cast<double>(steppedPan));
        QCOMPARE(audio.value("fileBufferingReadAheadSize").toInteger(), qint64(readAhead));
        QCOMPARE(audio.value("playheadBehavior").toInt(), playhead);
        QCOMPARE(audio.value("hotPlugNotificationMode").toInt(), int(talcs::OutputContext::None));
    }
    {
        AppOptionsDialog reopened;
        openOptionsPage(reopened, AppOptionsGlobal::Audio);
        if (QTest::currentTestFailed())
            return;
        auto *gain = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("audioDeviceGain"));
        auto *pan = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("audioDevicePan"));
        auto *buffer = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("audioFileReadAhead"));
        auto *behavior = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("audioPlayheadBehavior"));
        QVERIFY(gain && pan && buffer && behavior);
        QCOMPARE(gain->property("numericValue").toDouble(), -6.0);
        QCOMPARE(pan->property("numericValue").toInt(), 26);
        QCOMPARE(buffer->property("numericValue").toInt(), readAhead);
        QCOMPARE(behavior->property("selectedValue").toInt(), playhead);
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
        QCOMPARE(keyboardScroll->height(), keyboard->height());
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
            return keyboardScroll->mapToScene({x, keyboardScroll->height() - 8}).toPoint();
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
        auto *midiContent = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("optionsContent2"));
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
