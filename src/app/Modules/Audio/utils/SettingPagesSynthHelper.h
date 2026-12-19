#ifndef SETTINGPAGESSYNTHHELPER_H
#define SETTINGPAGESSYNTHHELPER_H

#include <QMutex>

#include <TalcsCore/NoteSynthesizer.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsMidi/MidiMessageIntegrator.h>
#include <TalcsMidi/MidiNoteSynthesizer.h>

class SettingPageSynthHelper : public QObject, public talcs::NoteSynthesizerDetector {
    Q_OBJECT
public:
    explicit SettingPageSynthHelper(QObject *parent = nullptr);
    ~SettingPageSynthHelper() override;

    void initializePreview();
    void updatePreviewParameters();

    void detectInterval(qint64 intervalLength) override;
    talcs::NoteSynthesizerDetectorMessage nextMessage() override;

    void toggleTestState(bool enabled);

    /// Plays a note through the live preview chain, which follows the unsaved
    /// control values of the hosting settings page.
    void noteOn(int key);
    void noteOff(int key);
    /// Drops queued preview notes and cuts the ones already sounding.
    void flushPreviewNotes();

    talcs::MixerAudioSource m_testMixer;
    talcs::NoteSynthesizer m_testSynthesizer;

    // Live preview chain of the settings pages' keyboards. It needs its own
    // NoteSynthesizer because MidiNoteSynthesizer takes over the detector of the
    // synthesizer it wraps, which would silence the preview score above.
    talcs::MidiNoteSynthesizer m_previewMidiSynthesizer;
    talcs::MidiMessageIntegrator m_previewMidiIntegrator;

    QMutex m_mutex;
    double m_currentPosition = 0;
    double m_currentInterval = 0;
    int m_currentScoreIndex = -1;
    QAtomicInteger<bool> isTestFinished = true;

    const talcs::NoteSynthesizerDetectorMessage *m_adoptedScores;

    int m_cachedGenerator;
    double m_cachedAmplitude;
    int m_cachedAttackMsec;
    int m_cachedDecayMsec;
    double m_cachedDecayRatio;
    int m_cachedReleaseMsec;

signals:
    void testFinished();
    /// The cached preview values changed, so a hosting page can mirror them on
    /// another live chain without waiting for the dialog to commit.
    void previewConfigChanged();

private:
    void syncPreviewConfig();
};

#endif // SETTINGPAGESSYNTHHELPER_H
