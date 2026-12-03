#include "tst_native_desktop.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WaveFixture.h"

#include "Automation/CoreRuntime.h"
#include "Automation/AppOptionsAutomationAdapter.h"
#include "Controller/PlaybackController.h"
#include "Modules/Audio/AudioContext.h"
#include "Modules/Audio/AudioSettings.h"
#include "Modules/Audio/subsystem/MidiSystem.h"
#include "Modules/Audio/utils/MidiPortList.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"

#include <lite/GUI/Controls/InlineEditLabel.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <TalcsCore/AudioBuffer.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsCore/NoteSynthesizer.h>
#include <TalcsCore/TransportAudioSource.h>
#include <TalcsDevice/AudioDriver.h>
#include <TalcsDevice/AudioDriverManager.h>
#include <TalcsMidi/MidiInputDevice.h>
#include <TalcsMidi/MidiMessageIntegrator.h>
#include <TalcsMidi/MidiMessageListener.h>
#include <rtmidi/RtMidi.h>

#include <QPointer>
#include <QScopeGuard>
#include <QThread>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QAbstractItemView>
#include <QQuickItem>
#include <QQuickWidget>
#include <QSignalSpy>
#include <QtTest/QTest>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <vector>

namespace {
    class MidiReceipt final : public talcs::MidiMessageListener {
    public:
        std::atomic_int noteOnCount = 0;
        std::atomic_int noteOffCount = 0;

    protected:
        bool processMessage(const talcs::MidiMessage &message) override {
            if (message.isNoteOnOrOff() && message.getChannel() == 16 &&
                message.getNoteNumber() == 69) {
                if (message.isNoteOn())
                    ++noteOnCount;
                if (message.isNoteOff())
                    ++noteOffCount;
            }
            return false;
        }
    };
}

void NativeDesktopTests::failedAudioDriverSelectionClearsTheReleasedDevice() {
    if (!qEnvironmentVariableIsSet("DSEL_TEST_GUI_LIFECYCLE")) {
        if (!AudioSystem::outputSystem()->outputContext()->device())
            QSKIP("No initialized output device is available for backend replacement");
        runIsolatedDesktopCase();
        return;
    }
    talcs::OutputContext output;
    QVERIFY(output.initialize(qEnvironmentVariable("DSEL_TEST_AUDIO_DRIVER"),
                              qEnvironmentVariable("DSEL_TEST_AUDIO_DEVICE")));
    const auto interaction = beginIsolatedDesktopInteraction();
    const auto driverName = output.driver()->name();
    QPointer<talcs::AudioDevice> previous = output.device();
    QVERIFY(previous && previous->isOpen());
    QVERIFY(!output.setDriver(QStringLiteral("unavailable-test-backend")));
    QVERIFY(previous.isNull());
    QVERIFY(!output.driver());
    QVERIFY(output.device() == nullptr);
    QVERIFY(output.setDriver(driverName));
    QVERIFY(output.device() && output.device()->isOpen());
}

void NativeDesktopTests::audioSettingsRollbackWithoutAnInitializedBackend() {
    if (!qEnvironmentVariableIsSet("DSEL_TEST_GUI_LIFECYCLE")) {
        runIsolatedDesktopCase();
        return;
    }
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    qputenv("DSEL_TEST_DATA_ROOT", directory.path().toUtf8());
    AppOptions options;
    AudioSystem audio;
    const auto interaction = beginIsolatedDesktopInteraction();
    auto *output = AudioSystem::outputSystem()->outputContext();
    QVERIFY(!output->driver() && !output->device());
    auto *mixer = output->controlMixer();
    const auto gain = mixer->gain();
    const auto pan = mixer->pan();
    const auto mode = output->hotPlugNotificationMode();
    auto services = Automation::createAppOptionsAutomationServices(&options);
    const auto original = services.snapshot().audio;
    const auto config = options.configPath();
    const auto backup = config + QStringLiteral(".backup");
    QVERIFY(QFile::rename(config, backup));
    const auto restoreFile = qScopeGuard([&] {
        if (QFile::exists(backup)) {
            if (QFileInfo(config).isDir())
                QVERIFY(QDir().rmdir(config));
            QVERIFY(QFile::rename(backup, config));
        }
    });
    QVERIFY(QDir().mkdir(config));
    auto target = original;
    target.deviceGain = 0.375;
    target.devicePan = -0.25;
    target.hotPlugNotificationMode = mode == talcs::OutputContext::None
                                         ? talcs::OutputContext::Omni
                                         : talcs::OutputContext::None;
    Automation::AudioDeviceSettingsPatchDto patch;
    patch.gain = target.deviceGain;
    patch.pan = target.devicePan;
    patch.hotPlugNotificationMode = target.hotPlugNotificationMode;
    const auto failed = services.applyAudioDevice(target, patch);
    QVERIFY(!failed);
    QCOMPARE(services.snapshot().audio, original);
    QCOMPARE(mixer->gain(), gain);
    QCOMPARE(mixer->pan(), pan);
    QCOMPARE(output->hotPlugNotificationMode(), mode);
    QVERIFY(!output->driver() && !output->device());
    QVERIFY(QDir().rmdir(config));
    QVERIFY(QFile::rename(backup, config));
    QVERIFY(services.applyAudioDevice(target, patch));
    QCOMPARE(mixer->gain(), static_cast<float>(target.deviceGain));
    QCOMPARE(mixer->pan(), static_cast<float>(target.devicePan));
    AppOptions stored;
    QCOMPARE(stored.audio()->obj.value("deviceGain").toDouble(), target.deviceGain);
    QCOMPARE(stored.audio()->obj.value("devicePan").toDouble(), target.devicePan);
}

void NativeDesktopTests::availableAudioDeviceRunsPublicPlayback() {
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(false), qPrintable(fixture.error));
    auto *output = AudioSystem::outputSystem();
    auto *deviceContext = output->outputContext();
    const auto requestedDriver = qEnvironmentVariable("DSEL_TEST_AUDIO_DRIVER");
    const auto requestedDevice = qEnvironmentVariable("DSEL_TEST_AUDIO_DEVICE");
    if (!requestedDriver.isEmpty()) {
        QVERIFY2(
            deviceContext->driverManager()->drivers().contains(requestedDriver),
            qPrintable(
                QStringLiteral("Configured audio driver is unavailable: %1").arg(requestedDriver)));
        QVERIFY2(output->setDriver(requestedDriver), qPrintable(requestedDriver));
    }
    auto *driver = deviceContext->driver();
    if (!requestedDevice.isEmpty()) {
        QVERIFY2(driver, "The configured audio device has no initialized driver");
        QVERIFY2(driver->devices().contains(requestedDevice), qPrintable(requestedDevice));
        QVERIFY2(output->setDevice(requestedDevice), qPrintable(requestedDevice));
    }
    if (requestedDriver.isEmpty() && requestedDevice.isEmpty()) {
        if (!driver)
            QSKIP("No native audio output backend is available");
        if (!deviceContext->device() && driver->devices().isEmpty())
            QSKIP("No audio output devices are enumerated");
    }
    QVERIFY2(deviceContext->device(), "An enumerated output device could not be initialized");
    QVERIFY2(deviceContext->device()->isOpen(), qPrintable(deviceContext->device()->errorString()));
    const auto originalBufferSize = deviceContext->adoptedBufferSize();
    const auto originalSampleRate = deviceContext->adoptedSampleRate();
    const auto originalDriverName = driver->name();
    const auto originalDeviceName = deviceContext->device()->name();
    const auto originalConfiguredDeviceName = AudioSettings::deviceName();
    const auto originalPlayheadBehavior = AudioSettings::playheadBehavior();
    auto &runtime = *fixture.context->m_coreRuntime;
    const auto command = [&] {
        return Automation::CommandContext{.expected = runtime.documentVersion(),
                                          .source = Automation::InvocationSource::PublicJsonRpc};
    };
    const auto restore = qScopeGuard([&] {
        runtime.playback().stop(command());
        if (!deviceContext->driver() || deviceContext->driver()->name() != originalDriverName)
            QVERIFY(output->setDriver(originalDriverName));
        if (deviceContext->device() && deviceContext->device()->name() != originalDeviceName)
            QVERIFY(output->setDevice(originalDeviceName));
        output->setAdoptedBufferSize(originalBufferSize);
        output->setAdoptedSampleRate(originalSampleRate);
        AudioSettings::setDeviceName(originalConfiguredDeviceName);
        AudioSettings::setPlayheadBehavior(originalPlayheadBehavior);
    });

    TestSupport::MainWindowFixture mainWindow;
    mainWindow.show();
    if (QTest::currentTestFailed())
        return;
    const auto beforeSettings = runtime.documentVersion();
    const auto modelBeforeSettings = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    {
        QVERIFY(!output->setDriver(QStringLiteral("unavailable-test-backend")));
        QVERIFY(!deviceContext->driver() && !deviceContext->device());
        AppOptionsDialog page;
        TestSupport::openOptionsPage(page, AppOptionsGlobal::Audio);
        if (QTest::currentTestFailed())
            return;
        auto *drivers = TestSupport::settingsItem(page.rootObject(), QStringLiteral("audioDriver"));
        auto *devices = TestSupport::settingsItem(page.rootObject(), QStringLiteral("audioDevice"));
        auto *buffers = TestSupport::settingsItem(page.rootObject(), QStringLiteral("audioBufferSize"));
        auto *rates = TestSupport::settingsItem(page.rootObject(), QStringLiteral("audioSampleRate"));
        auto *testDevice = TestSupport::settingsItem(page.rootObject(), QStringLiteral("audioDeviceTest"));
        QVERIFY(drivers && devices && buffers && rates && testDevice);
        QVERIFY(drivers->property("selectedValue").isNull());
        QVERIFY(!devices->isEnabled() && !buffers->isEnabled() && !rates->isEnabled());
        QVERIFY(!testDevice->isEnabled());
        const auto select = [&](QQuickItem *choice, const QVariant &value) {
            const int index = TestSupport::settingIndex(choice, value);
            QVERIFY(index >= 0);
            TestSupport::chooseSetting(page, choice, index);
            QCOMPARE(choice->property("selectedValue"), value);
        };
        select(drivers, originalDriverName);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(deviceContext->driver() && deviceContext->device());
        QCOMPARE(deviceContext->driver()->name(), originalDriverName);
        QVERIFY(deviceContext->device()->isOpen());
        QVERIFY(devices->isEnabled() && testDevice->isEnabled());
        QVERIFY(TestSupport::settingIndex(drivers, QVariant{}) < 0);
        // The combo shows the default entry when the configured name is empty for that device.
        if (deviceContext->device()->name() != originalDeviceName) {
            select(devices, originalDeviceName);
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(AudioSettings::deviceName(), originalDeviceName);
        }
        QCOMPARE(devices->property("selectedValue").toString(), AudioSettings::deviceName());
        AppOptions recovered;
        QCOMPARE(recovered.audio()->obj.value(QStringLiteral("driverName")).toString(),
                 originalDriverName);
        QCOMPARE(recovered.audio()->obj.value(QStringLiteral("deviceName")).toString(),
                 AudioSettings::deviceName());
        const auto sizes = deviceContext->device()->availableBufferSizes();
        const auto alternative = std::find_if(sizes.cbegin(), sizes.cend(), [&](qint64 size) {
            return size > 0 && size <= 8192 && size != originalBufferSize;
        });
        const auto selectedSize = alternative == sizes.cend() ? originalBufferSize : *alternative;
        if (sizes.isEmpty())
            QVERIFY(!buffers->isEnabled());
        else
            select(buffers, selectedSize);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->device()->bufferSize(), selectedSize);
        QCOMPARE(AudioSettings::adoptedBufferSize(), selectedSize);
        const auto sampleRates = deviceContext->device()->availableSampleRates();
        const auto alternativeRate =
            std::find_if(sampleRates.cbegin(), sampleRates.cend(), [&](double rate) {
                return rate >= 22050 && rate <= 96000 && rate != originalSampleRate;
            });
        const auto selectedRate =
            alternativeRate == sampleRates.cend() ? originalSampleRate : *alternativeRate;
        if (sampleRates.isEmpty())
            QVERIFY(!rates->isEnabled());
        else
            select(rates, selectedRate);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->device()->sampleRate(), selectedRate);
        QCOMPARE(AudioSettings::adoptedSampleRate(), selectedRate);
        AppOptions reopened;
        QCOMPARE(reopened.audio()->obj.value(QStringLiteral("adoptedBufferSize")).toInteger(),
                 selectedSize);
        QCOMPARE(reopened.audio()->obj.value(QStringLiteral("adoptedSampleRate")).toDouble(),
                 selectedRate);
        page.close();
        mainWindow.window->requestActivate();
        QTRY_VERIFY(mainWindow.window->isActive());
        QTRY_VERIFY(!QApplication::activePopupWidget());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    QCOMPARE(runtime.documentVersion(), beforeSettings);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), modelBeforeSettings);

    const auto currentDeviceName = deviceContext->device()->name();
    const auto currentBufferSize = deviceContext->adoptedBufferSize();
    const auto currentSampleRate = deviceContext->adoptedSampleRate();
    const auto *settingsUndo = historyManager->nextUndoEntry();
    const Automation::AudioDeviceSettingsPatchDto patch{
        .driverName = originalDriverName,
        .deviceName = originalDeviceName,
        .bufferSize = originalBufferSize,
        .sampleRate = originalSampleRate,
    };
    const auto preview = runtime.settings().updateAudioDevice(
        {.validateOnly = true, .source = Automation::InvocationSource::PublicJsonRpc}, patch);
    QVERIFY2(preview, qPrintable(preview ? QString{} : preview.getError().message));
    QVERIFY(preview.get().validatedOnly);
    QCOMPARE(deviceContext->device()->name(), currentDeviceName);
    QCOMPARE(deviceContext->adoptedBufferSize(), currentBufferSize);
    QCOMPARE(deviceContext->adoptedSampleRate(), currentSampleRate);
    const auto applied = runtime.settings().updateAudioDevice(
        {.source = Automation::InvocationSource::PublicJsonRpc}, patch);
    QVERIFY2(applied, qPrintable(applied ? QString{} : applied.getError().message));
    QVERIFY(!applied.get().validatedOnly);
    QVERIFY(deviceContext->device()->isOpen());
    QCOMPARE(deviceContext->driver()->name(), originalDriverName);
    QCOMPARE(deviceContext->device()->name(), originalDeviceName);
    QCOMPARE(deviceContext->adoptedBufferSize(), originalBufferSize);
    QCOMPARE(deviceContext->adoptedSampleRate(), originalSampleRate);
    const auto queried = runtime.settings().queryPublicSettings({QStringLiteral("audio_device")});
    QVERIFY(queried && queried.get().audioDevice);
    const auto &publicDevice = *queried.get().audioDevice;
    QCOMPARE(publicDevice.configured.driverName, publicDevice.effective.driverName);
    QCOMPARE(publicDevice.configured.deviceName, publicDevice.effective.deviceName);
    QCOMPARE(publicDevice.configured.bufferSize, publicDevice.effective.bufferSize);
    QCOMPARE(publicDevice.configured.sampleRate, publicDevice.effective.sampleRate);
    AppOptions persisted;
    QCOMPARE(persisted.audio()->obj.value(QStringLiteral("driverName")).toString(),
             originalDriverName);
    QCOMPARE(persisted.audio()->obj.value(QStringLiteral("deviceName")).toString(),
             originalDeviceName);
    QCOMPARE(persisted.audio()->obj.value(QStringLiteral("adoptedBufferSize")).toInteger(),
             originalBufferSize);
    QCOMPARE(persisted.audio()->obj.value(QStringLiteral("adoptedSampleRate")).toDouble(),
             originalSampleRate);
    // An empty device name selects the driver's default endpoint and stays empty when persisted,
    // so a later startup follows the system default instead of pinning the endpoint.
    const auto defaultDeviceName = deviceContext->driver()->defaultDevice();
    if (!defaultDeviceName.isEmpty()) {
        const auto defaultApplied = runtime.settings().updateAudioDevice(
            {.source = Automation::InvocationSource::PublicJsonRpc},
            {.driverName = originalDriverName, .deviceName = QString{}});
        QVERIFY2(defaultApplied,
                 qPrintable(defaultApplied ? QString{} : defaultApplied.getError().message));
        QVERIFY(deviceContext->device() && deviceContext->device()->isOpen());
        QCOMPARE(deviceContext->device()->name(), defaultDeviceName);
        AppOptions persistedDefault;
        QCOMPARE(persistedDefault.audio()->obj.value(QStringLiteral("deviceName")).toString(),
                 QString{});
        const auto driverOnlyApplied = runtime.settings().updateAudioDevice(
            {.source = Automation::InvocationSource::PublicJsonRpc},
            {.driverName = originalDriverName});
        QVERIFY2(driverOnlyApplied,
                 qPrintable(driverOnlyApplied ? QString{} : driverOnlyApplied.getError().message));
        AppOptions persistedDriverOnly;
        QCOMPARE(persistedDriverOnly.audio()->obj.value(QStringLiteral("deviceName")).toString(),
                 QString{});
        const auto concreteApplied = runtime.settings().updateAudioDevice(
            {.source = Automation::InvocationSource::PublicJsonRpc},
            {.driverName = originalDriverName, .deviceName = originalConfiguredDeviceName});
        QVERIFY2(concreteApplied,
                 qPrintable(concreteApplied ? QString{} : concreteApplied.getError().message));
    }
    QCOMPARE(runtime.documentVersion(), beforeSettings);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), modelBeforeSettings);
    QCOMPARE(historyManager->nextUndoEntry(), settingsUndo);

    auto *controls = mainWindow.window->controls()->findChild<PlaybackView *>();
    QVERIFY(controls);
    auto *transportWidget = controls->quickTransportWidget();
    QVERIFY(transportWidget && transportWidget->rootObject());
    auto *strip = transportWidget->rootObject();
    auto *input = strip->window();
    QCOMPARE(input, mainWindow.window.get());
    auto *play = strip->findChild<QQuickItem *>(QStringLiteral("btnPlay"));
    auto *pause = strip->findChild<QQuickItem *>(QStringLiteral("btnPause"));
    auto *stop = strip->findChild<QQuickItem *>(QStringLiteral("btnStop"));
    const auto click = [input](QQuickItem *button) {
        QTest::mouseClick(input, Qt::LeftButton, {}, TestSupport::quickCenter(button));
    };
    auto *position = strip->findChild<QQuickItem *>(QStringLiteral("elTime"));
    QVERIFY(play && pause && stop && position);
    const auto path = fixture.directory.filePath(QStringLiteral("silence.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(48000 * 8, 0.0f)));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Audio;
    clip.properties.name = QStringLiteral("Silent playback fixture");
    clip.properties.length = 7680;
    clip.properties.clipLen = 7680;
    clip.audioPath = path;
    Automation::TrackDraftDto track;
    track.clips.append(clip);
    document.tracks.append(track);
    QVERIFY(runtime.documents().commitNewDocument(command(), document));
    auto *audioClip =
        dynamic_cast<AudioClip *>(*fixture.context->m_appModel->tracks().first()->clips().begin());
    QVERIFY(audioClip);
    QTRY_VERIFY(audioClip->audioInfo().frames > 0 && !audioClip->audioInfo().peakCache.isEmpty());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    const auto snapshot = [&] { return runtime.playback().getPlayback(before.documentId); };
    auto *audio = AudioContext::instance();
    auto *transport = audio->transport();
    const auto &timeline = fixture.context->m_appModel->timeline();
    const auto transportTick = [&] {
        return timeline.msToTick(transport->position() * 1000.0 / audio->preMixer()->sampleRate());
    };
    for (const auto behavior : {0, 1, 2}) {
        qInfo() << "Playback policy:" << behavior;
        AudioSettings::setPlayheadBehavior(behavior);
        QCOMPARE(AudioSettings::playheadBehavior(), behavior);
        QVERIFY(runtime.playback().seek(command(), 480));
        QSignalSpy visualPositions(playbackController, &PlaybackController::visualPositionChanged);
        click(play);
        QTRY_VERIFY(snapshot() && snapshot().get().state == Automation::PlaybackState::Playing);
        QVERIFY(deviceContext->device()->isStarted());
        QVERIFY(play->property("checked").toBool() && !pause->property("checked").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(playbackController->position() > 500, 5000);
        QTRY_VERIFY(
            std::any_of(visualPositions.cbegin(), visualPositions.cend(),
                        [](const auto &arguments) { return arguments.first().toDouble() > 480; }));
        QTRY_COMPARE(position->property("text").toString(), timeline.getBarBeatTickTime(
                         static_cast<int>(playbackController->position())));
        click(pause);
        QTRY_COMPARE(transport->playbackStatus(), talcs::TransportAudioSource::Paused);
        QTRY_VERIFY(snapshot() && snapshot().get().state == Automation::PlaybackState::Paused);
        QVERIFY(!play->property("checked").toBool() && pause->property("checked").toBool());
        // The last audio position report can reach the UI after the pause acknowledgement.
        QTRY_VERIFY2(qAbs(playbackController->position() - transportTick()) < 1.0,
                     qPrintable(QStringLiteral("Pause at policy %1 left UI tick %2 at engine tick %3")
                                    .arg(behavior).arg(playbackController->position())
                                    .arg(transportTick())));
        const auto pausedAt = playbackController->position();
        QVERIFY(pausedAt > 480);
        click(stop);
        QTRY_VERIFY(snapshot() && snapshot().get().state == Automation::PlaybackState::Stopped);
        QVERIFY(!play->property("checked").toBool() && !pause->property("checked").toBool());
        const auto stoppedAt = behavior == 0 ? 480.0 : pausedAt;
        QTRY_VERIFY2(qAbs(playbackController->position() - stoppedAt) < 1.0,
                     qPrintable(QStringLiteral("Stop at policy %1 left UI tick %2 instead of %3")
                                    .arg(behavior).arg(playbackController->position())
                                    .arg(stoppedAt)));
        QCOMPARE(playbackController->lastPosition(), 480.0);

        QTest::keyClick(mainWindow.window.get(), Qt::Key_Space);
        QTRY_VERIFY(snapshot() && snapshot().get().state == Automation::PlaybackState::Playing);
        const auto restartAt = behavior == 1 ? pausedAt : 480;
        QTRY_VERIFY2_WITH_TIMEOUT(
            playbackController->position() > restartAt,
            qPrintable(QStringLiteral("Restart did not advance: policy=%1 position=%2 start=%3 "
                                      "controller=%4 transport=%5")
                           .arg(behavior)
                           .arg(playbackController->position())
                           .arg(restartAt)
                           .arg(playbackController->playbackStatus())
                           .arg(AudioContext::instance()->transport()->playbackStatus())),
            5000);
        QVERIFY(qAbs(playbackController->lastPosition() - restartAt) < 1.0);
        QTest::keyClick(mainWindow.window.get(), Qt::Key_Space);
        QTRY_VERIFY(snapshot() && snapshot().get().state == Automation::PlaybackState::Paused);
        QVERIFY(!play->property("checked").toBool() && pause->property("checked").toBool());
        QVERIFY(runtime.playback().stop(command()));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
        QVERIFY(!historyManager->canUndo());
    }
}

void NativeDesktopTests::configuredMidiLoopbackFeedsLiveSynthesizer() {
    const auto inputName = qEnvironmentVariable("DSEL_TEST_MIDI_INPUT");
    const auto outputName = qEnvironmentVariable("DSEL_TEST_MIDI_OUTPUT");
    if (inputName.isEmpty() && outputName.isEmpty())
        QSKIP("Set DSEL_TEST_MIDI_INPUT and DSEL_TEST_MIDI_OUTPUT to a dedicated loopback route");
    QVERIFY2(!inputName.isEmpty() && !outputName.isEmpty(),
             "Both MIDI loopback port names are required");
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    const auto portNames = MidiSystem::availableDevices();
    QVERIFY2(portNames, "MIDI port enumeration failed");
    const MidiPortList ports(*portNames);
    const auto inputIndex = ports.names().indexOf(inputName);
    QVERIFY2(inputIndex >= 0,
             qPrintable(QStringLiteral("Configured MIDI input is unavailable: %1").arg(inputName)));
    const auto inputId = ports.ids().at(inputIndex);
    auto *midi = AudioSystem::midiSystem();
    QVERIFY2(midi->setDeviceId(inputId), qPrintable(inputName));
    QVERIFY(midi->device() && midi->device()->isOpen());
    QCOMPARE(midi->device()->name(), inputName);
    AppOptions reopened;
    QCOMPARE(reopened.audio()->obj.value(QStringLiteral("midiDeviceId")).toString(), inputId);
    midi->setGenerator(talcs::NoteSynthesizer::Sine);
    midi->setAttackMsec(5);
    midi->setDecayMsec(5);
    midi->setDecayRatio(1.0);
    midi->setReleaseMsec(10);
    auto *integrator = midi->integrator();
    QVERIFY(integrator->open(256, 48000));
    MidiReceipt received;
    midi->device()->listener()->addFilter(&received);
    const auto detach = qScopeGuard([&] {
        midi->device()->listener()->removeFilter(&received);
        integrator->close();
        midi->device()->close();
    });
    try {
        RtMidiOut sender;
        unsigned int outputIndex = sender.getPortCount();
        for (unsigned int index = 0; index < sender.getPortCount(); ++index) {
            if (QString::fromStdString(sender.getPortName(index)) == outputName) {
                outputIndex = index;
                break;
            }
        }
        QVERIFY2(outputIndex < sender.getPortCount(),
                 qPrintable(
                     QStringLiteral("Configured MIDI output is unavailable: %1").arg(outputName)));
        sender.openPort(outputIndex, "DS Editor test loopback");
        QVERIFY(sender.isPortOpen());
        const std::vector<unsigned char> noteOn{0x9f, 69, 16};
        const std::vector<unsigned char> noteOff{0x8f, 69, 0};
        const auto releaseNote = qScopeGuard([&] {
            try {
                sender.sendMessage(&noteOff);
            } catch (const std::exception &error) {
                qWarning() << "MIDI loopback cleanup:" << error.what();
            }
        });
        sender.sendMessage(&noteOn);
        QTRY_COMPARE_WITH_TIMEOUT(received.noteOnCount.load(), 1, 5000);
        talcs::AudioBuffer buffer(2, 256);
        QCOMPARE(integrator->read(&buffer), qint64{256});
        bool nonzero = false;
        for (int channel = 0; channel < buffer.channelCount(); ++channel) {
            for (qint64 sample = 0; sample < buffer.sampleCount(); ++sample) {
                const auto value = buffer.sample(channel, sample);
                QVERIFY(std::isfinite(value));
                nonzero |= value != 0.0f;
            }
        }
        QVERIFY(nonzero);
        sender.sendMessage(&noteOff);
        QTRY_COMPARE_WITH_TIMEOUT(received.noteOffCount.load(), 1, 5000);
        for (int block = 0; block < 4; ++block)
            QCOMPARE(integrator->read(&buffer), qint64{256});
        for (int channel = 0; channel < buffer.channelCount(); ++channel)
            for (qint64 sample = 0; sample < buffer.sampleCount(); ++sample)
                QCOMPARE(buffer.sample(channel, sample), 0.0f);
    } catch (const std::exception &error) {
        QFAIL(error.what());
    }
}
