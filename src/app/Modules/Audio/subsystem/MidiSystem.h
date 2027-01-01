#ifndef MIDISYSTEM_H
#define MIDISYSTEM_H

#include <functional>
#include <memory>

#include <QObject>
#include <QString>
#include <QStringList>

#include <Modules/Audio/AudioSettings.h>
#include <Modules/Audio/utils/MidiPortList.h>

class MidiInputBackend;
class MidiInputWorker;
struct MidiInputState;
class QThread;
class QTimer;

namespace talcs {

    class MixerAudioSource;

    class MidiMessageIntegrator;
    class MidiNoteSynthesizer;
}

class MidiSystem : public QObject {
    Q_OBJECT
public:
    explicit MidiSystem(QObject *parent = nullptr);
    MidiSystem(std::unique_ptr<MidiInputBackend> backend, QObject *parent);
    ~MidiSystem() override;

    void initialize();

    bool isDeviceReady() const;
    /// The port this system keeps open. It is remembered while the port is
    /// unplugged, so the device is reopened once the port comes back.
    QString deviceId() const;
    /// Switch after a fresh poll. Only the latest request receives a completion.
    void requestDevice(const QString &deviceId, std::function<void(bool)> finished = {});
    QString deviceErrorString() const;
    /// The ports seen by the last poll.
    MidiPortList ports() const;

    /// Starts a poll unless one is already in flight.
    void refreshDevices();

    talcs::MidiMessageIntegrator *integrator() const;
    talcs::MidiNoteSynthesizer *synthesizer() const;

    void setGenerator(int g) const;
    int generator() const;
    void setAmplitudeDecibel(double dB) const;
    double amplitudeDecibel() const;
    void setAttackMsec(int msec) const;
    int attackMsec() const;
    void setDecayMsec(int msec) const;
    int decayMsec() const;
    void setDecayRatio(double ratio) const;
    double decayRatio() const;
    void setReleaseMsec(int msec) const;
    int releaseMsec() const;
    void setFrequencyOfA(double frequency) const;
    double frequencyOfA() const;

    /// Configures the input synthesizer without storing the values, so a
    /// settings page can let an attached keyboard follow its unsaved controls.
    /// The stored settings keep the last committed configuration.
    void applySynthesizerConfig(int generator, double amplitudeDecibel, int attackMsec,
                                int decayMsec, double decayRatio, int releaseMsec) const;

    static void updateControl();

    /// How often the port list is polled. A shorter interval detects an
    /// unplugged device sooner, but every poll enumerates the MIDI ports.
    static constexpr int refreshIntervalMsec = 2000;

signals:
    /// The set of available ports changed.
    void devicesChanged();
    /// The open device changed: another device, a lost one, or an error.
    void deviceChanged();

private:
    void publishInput(const MidiInputState &state);
    std::unique_ptr<MidiInputBackend> m_backend;
    QThread *m_inputThread = nullptr;
    MidiInputWorker *m_worker = nullptr;
    bool m_refreshing = false;
    bool m_ready = false;
    QString m_pendingId;
    std::function<void(bool)> m_selectionFinished;
    std::shared_ptr<talcs::MidiMessageIntegrator> m_integrator;
    talcs::MidiNoteSynthesizer *m_synthesizer;
    std::unique_ptr<talcs::MixerAudioSource> m_synthesizerMixer;
    QTimer *m_refreshTimer = nullptr;
    MidiPortList m_ports;
    QString m_deviceId;
    QString m_error;

    /// The values the input synthesizer plays with. Kept in milliseconds so a
    /// sample-rate change can rebuild the durations from what is sounding
    /// instead of from the stored settings.
    struct SynthesizerConfig {
        int generator = AudioSettings::MidiSynthesizerDefaults::Generator;
        double amplitudeDecibel = AudioSettings::MidiSynthesizerDefaults::Amplitude;
        int attackMsec = AudioSettings::MidiSynthesizerDefaults::AttackMsec;
        int decayMsec = AudioSettings::MidiSynthesizerDefaults::DecayMsec;
        double decayRatio = AudioSettings::MidiSynthesizerDefaults::DecayRatio;
        int releaseMsec = AudioSettings::MidiSynthesizerDefaults::ReleaseMsec;
    };

    mutable SynthesizerConfig m_config;

    /// Pushes m_config into the synthesizer, at sampleRate when given.
    void pushConfig(double sampleRate = {}) const;
    void updateRateOnSampleRateChange(double sampleRate) const;
};


#endif // MIDISYSTEM_H
