#include "AudioPage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/Audio/AudioSettings.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/OutputSystem.h"
#include "Modules/Audio/utils/DeviceTester.h"
#include <lite/Support/SystemUtils.h>
#include <TalcsCore/Decibels.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsDevice/AudioDevice.h>
#include <TalcsDevice/AudioDriver.h>
#include <TalcsDevice/AudioDriverManager.h>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QLocale>
#include <QUrl>
#include <cmath>

AudioPage::AudioPage(AppOptionsDialog *host) : OptionPageModel(host, AppOptionsGlobal::Audio) {
    refreshDevices();
}

AudioPage::~AudioPage() {
    auto *output = AudioSystem::outputSystem();
    if (m_hotPlug)
        output->outputContext()->setHotPlugNotificationMode(
            static_cast<talcs::OutputContext::HotPlugNotificationMode>(*m_hotPlug));
    if (m_readAhead)
        output->setFileBufferingReadAheadSize(*m_readAhead);
}

void AudioPage::refreshDevices() {
    disconnect(m_deviceChanges);
    const auto *context = AudioSystem::outputSystem()->outputContext();
    auto *manager = context->driverManager();
    m_drivers.clear();
    for (const auto &id : manager->drivers()) {
        const auto *driver = manager->driver(id);
        m_drivers.append(choice(driver ? driver->displayName() : id, id));
    }
    auto *driver = context->driver();
    m_devices = driver ? driver->devices() : QStringList{};
    m_hasDefault = driver && !driver->defaultDevice().isEmpty();
    if (driver)
        m_deviceChanges =
            connect(driver, &talcs::AudioDriver::deviceChanged, this, &AudioPage::refreshDevices);
    const auto *device = context->device();
    m_buffers = device ? device->availableBufferSizes() : QList<qint64>{};
    m_rates = device ? device->availableSampleRates() : QList<double>{};
    emit labelsChanged();
    emit valuesChanged();
}

QVariantMap AudioPage::values() const {
    const auto *output = AudioSystem::outputSystem();
    const auto *context = output->outputContext();
    auto *mixer = context->controlMixer();
    const auto *driver = context->driver();
    const auto *device = context->device();
    QVariant endpoint;
    if (driver && device) {
        if (m_hasDefault && AudioSettings::deviceName().isEmpty())
            endpoint = QStringLiteral("");
        else if (m_devices.contains(device->name()))
            endpoint = device->name();
    }
    return {
        {"driver", driver ? QVariant(driver->name()) : QVariant{}},
        {"device", endpoint},
        {"canSelectDevice", driver != nullptr},
        {"canTest", device && output->isReady()},
        {"hasControlPanel", device != nullptr},
        {"buffer", context->adoptedBufferSize()},
        {"rate", context->adoptedSampleRate()},
        {"canSelectBuffer", !m_buffers.isEmpty()},
        {"canSelectRate", !m_rates.isEmpty()},
        {"hotPlug", m_hotPlug.value_or(context->hotPlugNotificationMode())},
        {"gain", qBound(-96.0f, talcs::Decibels::gainToDecibels(mixer->gain()), 6.0f)},
        {"pan", qRound(mixer->pan() * 100)},
        {"playhead", AudioSettings::playheadBehavior()},
        {"readAhead", m_readAhead.value_or(AudioSettings::fileBufferingReadAheadSize())}
    };
}

QVariantMap AudioPage::choices() const {
    const auto *context = AudioSystem::outputSystem()->outputContext();
    QVariantList drivers = m_drivers;
    if (!context->driver())
        drivers.append(choice(tr("(Not working)"), {}));
    QVariantList devices;
    if (context->driver()) {
        if (m_hasDefault)
            devices.append(choice(tr("Default device"), QStringLiteral("")));
        for (const auto &name : m_devices)
            devices.append(choice(name, name));
        const auto *device = context->device();
        if (!device)
            devices.append(choice(tr("(Not working)"), {}));
        else if (!(m_hasDefault && AudioSettings::deviceName().isEmpty()) &&
                 !m_devices.contains(device->name()))
            devices.append(choice(device->name() + tr("(Not working)"), {}));
    }
    QVariantList buffers;
    for (const auto value : m_buffers)
        buffers.append(choice(QLocale().toString(value), value));
    QVariantList rates;
    for (const auto value : m_rates)
        rates.append(choice(QLocale().toString(value), value));
    const QVariantList hotPlug{
        choice(tr("Notify when any device added or removed"), int(talcs::OutputContext::Omni)),
        choice(tr("Notify when current device removed"), int(talcs::OutputContext::Current)),
        choice(tr("Do not notify"), int(talcs::OutputContext::None))};
    const QVariantList playhead{
        choice(tr("Return to the start position after stopped"), 0),
        choice(
            tr("Keep at current position after stopped, and play from current position next time"),
            1),
        choice(tr("Keep at current position after stopped, but play from the start position next "
                  "time"),
               2)};
    return {
        {"driver",   drivers },
        {"device",   devices },
        {"buffer",   buffers },
        {"rate",     rates   },
        {"hotPlug",  hotPlug },
        {"playhead", playhead}
    };
}

void AudioPage::preview(const QString &key, double value) {
    auto *mixer = AudioSystem::outputSystem()->outputContext()->controlMixer();
    if (key == QStringLiteral("gain")) {
        if (!m_previewGain)
            m_previewGain = mixer->gain();
        mixer->setGain(talcs::Decibels::decibelsToGain(static_cast<float>(value)));
    } else if (key == QStringLiteral("pan")) {
        if (!m_previewPan)
            m_previewPan = mixer->pan();
        mixer->setPan(static_cast<float>(value / 100.0));
    }
}

bool AudioPage::commit(const QString &key, const QVariant &value) {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return fail(QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."));
    auto *output = AudioSystem::outputSystem();
    auto *context = output->outputContext();
    if (key == QStringLiteral("readAhead") || key == QStringLiteral("playhead") ||
        key == QStringLiteral("hotPlug")) {
        const auto snapshot = runtime->settings().getSettings();
        if (!snapshot)
            return fail(snapshot.getError().message);
        auto settings = snapshot.get().audio;
        if (key == QStringLiteral("readAhead"))
            settings.fileBufferingReadAheadSize = value.toLongLong();
        else if (key == QStringLiteral("hotPlug"))
            settings.hotPlugNotificationMode = value.toInt();
        else
            settings.playheadBehavior = value.toInt();
        const auto result = runtime->settings().updateAudio({}, settings);
        if (!result)
            return fail(result.getError().message);
        if (key == QStringLiteral("readAhead"))
            m_readAhead = settings.fileBufferingReadAheadSize;
        else if (key == QStringLiteral("hotPlug"))
            m_hotPlug = settings.hotPlugNotificationMode;
        emit valuesChanged();
        return true;
    }
    Automation::AudioDeviceSettingsPatchDto change;
    const auto name = value.toString();
    if (key == QStringLiteral("driver") && !name.isEmpty()) {
        const QString previousDriver = context->driver() ? context->driver()->name() : QString{};
        const QString previousDevice = context->device() ? context->device()->name() : QString{};
        const auto previousBuffer = context->adoptedBufferSize();
        const auto previousRate = context->adoptedSampleRate();
        if (!context->setDriver(name)) {
            refreshDevices();
            const auto *driver = context->driverManager()->driver(name);
            emit writeFailed(
                QCoreApplication::translate("AppOptionsDialog", "Audio"),
                tr("Cannot initialize %1 driver").arg(driver ? driver->displayName() : name), true);
            return false;
        }
        change.driverName = name;
        const auto result = runtime->settings().updateAudioDevice({}, change);
        if (!result) {
            context->setDriver(previousDriver, talcs::OutputContext::DO_DoNotChangeAdoptedSpec);
            if (!previousDevice.isEmpty())
                context->setDevice(previousDevice, talcs::OutputContext::DO_DoNotChangeAdoptedSpec);
            context->setAdoptedBufferSize(previousBuffer);
            context->setAdoptedSampleRate(previousRate);
        }
        refreshDevices();
        return result || fail(result.getError().message);
    }
    if (key == QStringLiteral("device") && value.isValid())
        change.deviceName = name;
    else if (key == QStringLiteral("buffer"))
        change.bufferSize = value.toLongLong();
    else if (key == QStringLiteral("rate"))
        change.sampleRate = value.toDouble();
    else if (key == QStringLiteral("gain"))
        change.gain = talcs::Decibels::decibelsToGain(static_cast<float>(value.toDouble()));
    else if (key == QStringLiteral("pan"))
        change.pan = value.toDouble() / 100.0;
    else
        return false;
    const auto result = runtime->settings().updateAudioDevice({}, change);
    if (!result && m_previewGain)
        context->controlMixer()->setGain(*m_previewGain);
    if (!result && m_previewPan)
        context->controlMixer()->setPan(*m_previewPan);
    m_previewGain.reset();
    m_previewPan.reset();
    if (key == QStringLiteral("device"))
        refreshDevices();
    else
        emit valuesChanged();
    if (!result) {
        QString description = result.getError().message;
        if (key == QStringLiteral("device")) {
            description = tr("Audio device %1 is not available")
                              .arg(name.isEmpty() ? tr("Default device") : name) +
                          QLatin1Char('\n') + description;
        }
        emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Audio"), description,
                         true);
    }
    return bool(result);
}

void AudioPage::trigger(const QString &key) {
    auto *output = AudioSystem::outputSystem();
    if (key == QStringLiteral("test")) {
        if (output->isReady())
            DeviceTester::playTestSound();
        else
            emit writeFailed(tr("Cannot start audio playback"),
                             tr("Please check the status of the audio driver and device."), true);
    } else if (key == QStringLiteral("controlPanel")) {
        if (auto *device = output->outputContext()->device()) {
            if (SystemUtils::isWindows() &&
                device->driver()->name().startsWith(QStringLiteral("WASAPI")))
                QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:sound")));
            else
                device->openControlPanel();
        }
    }
}
