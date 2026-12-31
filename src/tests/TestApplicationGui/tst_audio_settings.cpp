#include "tst_application_gui.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/FixtureAudioDriver.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Audio/AudioSettings.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/OutputSystem.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/Pages/AudioPage.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/HistoryManager.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsDevice/AudioDriverManager.h>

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

#include <cmath>
#include <memory>

using TestSupport::openOptionsPage;

namespace {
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
        QPointer<MessageDialog> warning;
        QTRY_VERIFY((warning = TestSupport::visibleDialogForWindow<MessageDialog>(panel)));
        QVERIFY(warning->message().contains(name));
        QTest::keyClick(warning, Qt::Key_Escape);
        QTRY_VERIFY(!warning || !warning->isVisible());
    }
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
    auto fallback = std::make_unique<FixtureAudioDriver>(defaultDeviceAvailable,
                                                         QStringLiteral("fixture-fallback"));
    const auto restore = qScopeGuard([&] {
        const auto removeDriver = qScopeGuard([&] {
            if (manager->driver(driver->name()) == driver.get())
                QVERIFY(manager->removeDriver(driver.get()));
            if (manager->driver(fallback->name()) == fallback.get())
                QVERIFY(manager->removeDriver(fallback.get()));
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
    QVERIFY(manager->addAudioDriver(fallback.get()));
    // Startup can use a fallback while the saved driver was unavailable.
    QVERIFY(deviceContext->setDriver(fallback->name()));
    auto configured = original.get().audio;
    configured.driverName = driver->name();
    configured.deviceName.clear();
    configured.adoptedBufferSize = deviceContext->adoptedBufferSize();
    configured.adoptedSampleRate = deviceContext->adoptedSampleRate();
    QVERIFY(runtime.settings().updateAudio({}, configured));
    QCOMPARE(deviceContext->driver(), fallback.get());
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
        QCOMPARE(beforeDriver.get().audio.driverName, driver->name());
        QCOMPARE(drivers->property("selectedValue").toString(), fallback->name());
        const auto fallbackDevice = deviceContext->device()->name();
        const auto fallbackSelection = devices->property("selectedValue");
        driver->available = false;
        chooseUnavailableValue(panel, drivers, driver->name());
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(deviceContext->driver(), fallback.get());
        QVERIFY(deviceContext->device() && deviceContext->device()->isOpen());
        QCOMPARE(deviceContext->device()->name(), fallbackDevice);
        QCOMPARE(drivers->property("selectedValue").toString(), fallback->name());
        QCOMPARE(devices->property("selectedValue"), fallbackSelection);
        QVERIFY(devices->isEnabled() && buffer->isEnabled() && rate->isEnabled());
        QVERIFY(controlPanel->isEnabled());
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
        {
            TestSupport::FileWriteBlocker blocked(appOptions->configPath());
            QVERIFY(blocked.block());
            QSignalSpy changes(deviceContext, &talcs::OutputContext::deviceChanged);
            chooseUnavailableValue(panel, devices, QStringLiteral("Output B"));
            QVERIFY(changes.isEmpty());
            QCOMPARE(deviceContext->device(), previousOutput);
            QCOMPARE(devices->property("selectedValue"), previousChoice);
            QVERIFY(blocked.restore());
        }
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
    QSignalSpy published(appOptions, &AppOptions::optionsChanged);
    const auto failed = runtime.settings().updateAudioDevice({}, patch);
    QVERIFY(!failed);
    QVERIFY(published.isEmpty());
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
            const auto originalVariant = theme->currentVariantId();
            const auto restoreTheme = qScopeGuard([&] {
                QVERIFY(theme->applyTheme(originalTheme, originalVariant));
            });
            for (const auto &variant : {QStringLiteral("light"), QStringLiteral("dark")}) {
                QVERIFY(theme->applyTheme(QStringLiteral("lite"), variant));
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
