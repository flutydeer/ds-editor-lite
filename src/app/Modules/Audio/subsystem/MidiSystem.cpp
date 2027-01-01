#include "MidiSystem.h"
#include "MidiInputWorker.h"

#include <TalcsCore/NoteSynthesizer.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsCore/Decibels.h>
#include <TalcsDevice/AudioDevice.h>
#include <TalcsMidi/MidiMessageIntegrator.h>
#include <TalcsMidi/MidiNoteSynthesizer.h>

#include <QThread>
#include <QTimer>

#include <Modules/Audio/AudioSystem.h>
#include <Modules/Audio/subsystem/OutputSystem.h>
#include <Modules/Audio/AudioSettings.h>
#include <Modules/Audio/utils/AudioHelpers.h>

#include <utility>

static qint64 msecToSample(const int msec, double sampleRate = {}) {
    const auto audioDevice = AudioSystem::outputSystem()->outputContext()->device();
    sampleRate = qFuzzyIsNull(sampleRate)
                     ? audioDevice && audioDevice->isOpen() ? audioDevice->sampleRate() : 48000.0
                     : sampleRate;
    return AudioHelpers::msecToSample(msec, sampleRate);
}

MidiSystem::MidiSystem(QObject *parent) : MidiSystem(nullptr, parent) {
}

MidiSystem::MidiSystem(std::unique_ptr<MidiInputBackend> backend, QObject *parent)
    : QObject(parent), m_backend(std::move(backend)) {
    m_integrator = std::make_shared<talcs::MidiMessageIntegrator>();
    m_synthesizer = new talcs::MidiNoteSynthesizer;
    m_integrator->setStream(m_synthesizer, true);
    m_synthesizerMixer = std::make_unique<talcs::MixerAudioSource>();
    m_synthesizerMixer->addSource(m_integrator.get());
}

MidiSystem::~MidiSystem() {
    if (m_refreshTimer)
        m_refreshTimer->stop();
    if (m_inputThread) {
        m_inputThread->requestInterruption();
        QMetaObject::invokeMethod(m_worker, &MidiInputWorker::shutdown, Qt::QueuedConnection);
        // A driver call can hang indefinitely. The worker owns its device and
        // cleans up independently if it outlives the normal shutdown window.
        if (m_inputThread->wait(100))
            delete m_inputThread;
    }
}

void MidiSystem::initialize() {
    AudioSystem::outputSystem()->outputContext()->preMixer()->addSource(m_synthesizerMixer.get());
    connect(AudioSystem::outputSystem()->outputContext(), &talcs::OutputContext::sampleRateChanged,
            this, &MidiSystem::updateRateOnSampleRateChange);
    m_config = {
        AudioSettings::midiSynthesizerGenerator(),  AudioSettings::midiSynthesizerAmplitude(),
        AudioSettings::midiSynthesizerAttackMsec(), AudioSettings::midiSynthesizerDecayMsec(),
        AudioSettings::midiSynthesizerDecayRatio(), AudioSettings::midiSynthesizerReleaseMsec()};
    pushConfig();
    // The A4 frequency is not exposed in the UI anymore, so a value stored by an
    // older build must not retune the synthesizer.
    m_synthesizer->setFrequencyOfA(AudioSettings::MidiSynthesizerDefaults::FrequencyOfA);

    m_deviceId = AudioSettings::midiDeviceId();
    qDebug() << "Audio::MidiSystem: saved device id" << m_deviceId;
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setSingleShot(true);
    m_refreshTimer->setInterval(refreshIntervalMsec);
    connect(m_refreshTimer, &QTimer::timeout, this, [this] {
        if (m_refreshing) {
            qWarning() << "Audio::MidiSystem: waiting for MIDI input driver, polling paused";
            return;
        }
        refreshDevices();
    });
    refreshDevices();
}

bool MidiSystem::isDeviceReady() const {
    return m_ready;
}

QString MidiSystem::deviceId() const {
    return m_deviceId;
}

QString MidiSystem::deviceErrorString() const {
    return m_error;
}

MidiPortList MidiSystem::ports() const {
    return m_ports;
}

void MidiSystem::requestDevice(const QString &deviceId, std::function<void(bool)> finished) {
    if (deviceId.isEmpty()) {
        if (finished)
            finished(false);
        return;
    }
    m_pendingId = deviceId;
    m_selectionFinished = std::move(finished);
    refreshDevices();
}

void MidiSystem::refreshDevices() {
    if (m_refreshing)
        return;
    if (!m_inputThread) {
        // Use a dedicated thread: a blocked MIDI driver must never occupy the
        // global pool or hold up unrelated work when the application exits.
        m_inputThread = new QThread;
        m_inputThread->setObjectName(QStringLiteral("MIDI input"));
        m_worker = new MidiInputWorker(std::move(m_backend), m_integrator, m_deviceId);
        m_worker->moveToThread(m_inputThread);
        connect(m_inputThread, &QThread::finished, m_worker, &QObject::deleteLater);
        connect(m_inputThread, &QThread::finished, m_inputThread, &QObject::deleteLater);
        connect(m_worker, &MidiInputWorker::refreshed, this, &MidiSystem::publishInput);
        connect(m_worker, &MidiInputWorker::deviceLost, this, [this](const QString &error) {
            m_ready = false;
            m_error = error;
            emit deviceChanged();
        });
        m_inputThread->start();
    }
    m_refreshing = true;
    if (m_refreshTimer)
        m_refreshTimer->start();
    QMetaObject::invokeMethod(
        m_worker, [worker = m_worker, id = std::exchange(m_pendingId, {})] { worker->refresh(id); },
        Qt::QueuedConnection);
}

void MidiSystem::publishInput(const MidiInputState &state) {
    m_refreshing = false;
    if (!m_pendingId.isEmpty()) {
        // A newer selection supersedes this result, including its preference write.
        refreshDevices();
        return;
    }
    if (m_refreshTimer && !m_refreshTimer->isActive())
        m_refreshTimer->start();
    const auto finished = std::exchange(m_selectionFinished, {});
    const bool portsChanged = m_ports != state.ports;
    const bool inputChanged =
        m_deviceId != state.deviceId || m_ready != state.ready || m_error != state.error;
    m_ports = state.ports;
    m_deviceId = state.deviceId;
    m_ready = state.ready;
    m_error = state.error;
    if (inputChanged && m_ready && m_error.isEmpty() && AudioSettings::midiDeviceId() != m_deviceId)
        AudioSettings::setMidiDeviceId(m_deviceId);
    if (portsChanged)
        emit devicesChanged();
    if (inputChanged)
        emit deviceChanged();
    if (finished)
        finished(state.ready && state.error.isEmpty());
}

talcs::MidiMessageIntegrator *MidiSystem::integrator() const {
    return m_integrator.get();
}

talcs::MidiNoteSynthesizer *MidiSystem::synthesizer() const {
    return m_synthesizer;
}

void MidiSystem::setGenerator(int g) const {
    AudioSettings::setMidiSynthesizerGenerator(g);
    m_config.generator = g;
    pushConfig();
}

int MidiSystem::generator() const {
    Q_UNUSED(this)
    return AudioSettings::midiSynthesizerGenerator();
}

void MidiSystem::setAmplitudeDecibel(const double dB) const {
    AudioSettings::setMidiSynthesizerAmplitude(dB);
    m_config.amplitudeDecibel = dB;
    pushConfig();
}

double MidiSystem::amplitudeDecibel() const {
    Q_UNUSED(this)
    return AudioSettings::midiSynthesizerAmplitude();
}

void MidiSystem::setAttackMsec(const int msec) const {
    AudioSettings::setMidiSynthesizerAttackMsec(msec);
    m_config.attackMsec = msec;
    pushConfig();
}

int MidiSystem::attackMsec() const {
    Q_UNUSED(this)
    return AudioSettings::midiSynthesizerAttackMsec();
}

void MidiSystem::setDecayMsec(const int msec) const {
    AudioSettings::setMidiSynthesizerDecayMsec(msec);
    m_config.decayMsec = msec;
    pushConfig();
}

int MidiSystem::decayMsec() const {
    Q_UNUSED(this)
    return AudioSettings::midiSynthesizerDecayMsec();
}

void MidiSystem::setDecayRatio(const double ratio) const {
    AudioSettings::setMidiSynthesizerDecayRatio(ratio);
    m_config.decayRatio = ratio;
    pushConfig();
}

double MidiSystem::decayRatio() const {
    Q_UNUSED(this)
    return AudioSettings::midiSynthesizerDecayRatio();
}

void MidiSystem::setReleaseMsec(const int msec) const {
    AudioSettings::setMidiSynthesizerReleaseMsec(msec);
    m_config.releaseMsec = msec;
    pushConfig();
}

int MidiSystem::releaseMsec() const {
    Q_UNUSED(this)
    return AudioSettings::midiSynthesizerReleaseMsec();
}

void MidiSystem::setFrequencyOfA(const double frequency) const {
    AudioSettings::setMidiSynthesizerFrequencyOfA(frequency);
    if (qFuzzyIsNull(frequency)) {
        // TODO adjust by cent shift
    } else {
        m_synthesizer->setFrequencyOfA(frequency);
    }
}

void MidiSystem::applySynthesizerConfig(const int generator, const double amplitudeDecibel,
                                        const int attackMsec, const int decayMsec,
                                        const double decayRatio, const int releaseMsec) const {
    m_config = {generator, amplitudeDecibel, attackMsec, decayMsec, decayRatio, releaseMsec};
    pushConfig();
}

void MidiSystem::pushConfig(const double sampleRate) const {
    auto *noteSynthesizer = m_synthesizer->noteSynthesizer();
    noteSynthesizer->setGenerator(
        static_cast<talcs::NoteSynthesizer::Generator>(m_config.generator));
    noteSynthesizer->setAttackTime(msecToSample(m_config.attackMsec, sampleRate));
    noteSynthesizer->setDecayTime(msecToSample(m_config.decayMsec, sampleRate));
    noteSynthesizer->setDecayRatio(m_config.decayRatio);
    noteSynthesizer->setReleaseTime(msecToSample(m_config.releaseMsec, sampleRate));
    m_synthesizerMixer->setGain(
        talcs::Decibels::decibelsToGain(static_cast<float>(m_config.amplitudeDecibel)));
}

double MidiSystem::frequencyOfA() const {
    Q_UNUSED(this)
    return AudioSettings::midiSynthesizerFrequencyOfA();
}

void MidiSystem::updateControl() {
}

void MidiSystem::updateRateOnSampleRateChange(const double sampleRate) const {
    // Rebuild from the values the synthesizer is playing with, so an envelope
    // previewed from an open settings page survives the change.
    pushConfig(sampleRate);
}
