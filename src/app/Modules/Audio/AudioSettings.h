#ifndef AUDIOSETTINGS_H
#define AUDIOSETTINGS_H

#define AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(readName, writeName, valueType)                    \
public:                                                                                            \
    [[nodiscard]] static valueType readName();                                                     \
    static void writeName(const valueType &);

#define AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION_WITH_INDEX(readName, writeName, valueType)         \
public:                                                                                            \
    [[nodiscard]] static valueType readName(int index);                                            \
    static void writeName(int index, const valueType &);

#include <QString>
#include <QVariantMap>
#include <QtGlobal>

class AudioSettings {
public:
    // Defaults of the MIDI input synthesizer. The settings getters and the MIDI
    // settings page share them so a restore cannot drift from a fresh install.
    struct MidiSynthesizerDefaults {
        static constexpr int Generator = 2; // talcs::NoteSynthesizer::Triangle
        static constexpr double Amplitude = -9.0;
        static constexpr int AttackMsec = 10;
        static constexpr int DecayMsec = 1000;
        static constexpr double DecayRatio = 0.5;
        static constexpr int ReleaseMsec = 50;
        // The A4 setting is no longer exposed in the UI, so the synthesizer
        // always plays at concert pitch. Automation still sees the setting.
        static constexpr double FrequencyOfA = 440.0;
    };

    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(adoptedBufferSize, setAdoptedBufferSize, qint64)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(adoptedSampleRate, setAdoptedSampleRate, double)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(deviceGain, setDeviceGain, double)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(deviceName, setDeviceName, QString)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(devicePan, setDevicePan, double)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(driverName, setDriverName, QString)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(fileBufferingReadAheadSize,
                                            setFileBufferingReadAheadSize, qint64)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(hotPlugNotificationMode, setHotPlugNotificationMode,
                                            int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(playheadBehavior, setPlayheadBehavior, int)

    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(midiDeviceId, setMidiDeviceId, QString)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(midiSynthesizerAmplitude, setMidiSynthesizerAmplitude,
                                            double)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(midiSynthesizerAttackMsec, setMidiSynthesizerAttackMsec,
                                            int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(midiSynthesizerDecayMsec, setMidiSynthesizerDecayMsec,
                                            int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(midiSynthesizerDecayRatio, setMidiSynthesizerDecayRatio,
                                            double)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(midiSynthesizerFrequencyOfA,
                                            setMidiSynthesizerFrequencyOfA, double)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(midiSynthesizerGenerator, setMidiSynthesizerGenerator,
                                            int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(midiSynthesizerReleaseMsec,
                                            setMidiSynthesizerReleaseMsec, int)

    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(pseudoSingerReadEnergy, setPseudoSingerReadEnergy, bool)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(pseudoSingerReadPitch, setPseudoSingerReadPitch, bool)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION_WITH_INDEX(pseudoSingerSynthAmplitude,
                                                       setPseudoSingerSynthAmplitude, double)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION_WITH_INDEX(pseudoSingerSynthAttackMsec,
                                                       setPseudoSingerSynthAttackMsec, int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION_WITH_INDEX(pseudoSingerSynthDecayMsec,
                                                       setPseudoSingerSynthDecayMsec, int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION_WITH_INDEX(pseudoSingerSynthDecayRatio,
                                                       setPseudoSingerSynthDecayRatio, double)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION_WITH_INDEX(pseudoSingerSynthGenerator,
                                                       setPseudoSingerSynthGenerator, int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION_WITH_INDEX(pseudoSingerSynthReleaseMsec,
                                                       setPseudoSingerSynthReleaseMsec, int)

    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(vstEditorPort, setVstEditorPort, int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(vstPluginEditorUsesCustomTheme,
                                            setVstPluginEditorUsesCustomTheme, bool)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(vstPluginPort, setVstPluginPort, int)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(audioExporterClippingCheckEnabled,
                                            setAudioExporterClippingCheckEnabled, bool)
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(audioExporterIgnoredWarningFlag,
                                            setAudioExporterIgnoredWarningFlag, int)
    // Configuration of the last successful export, reused as the next default.
    AUDIO_AUDIO_SETTINGS_OPTION_DECLARATION(audioExporterLastConfig, setAudioExporterLastConfig,
                                            QVariantMap)
};

#endif // AUDIOSETTINGS_H
