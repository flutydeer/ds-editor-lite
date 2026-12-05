#include "SettingPagesSynthHelper.h"

#include <QRandomGenerator>

#include <TalcsCore/Decibels.h>
#include <TalcsMidi/MidiMessage.h>

#include <Modules/Audio/utils/AudioHelpers.h>
#include <Modules/Audio/AudioSettings.h>
#include <Modules/Audio/AudioSystem.h>
#include <Modules/Audio/subsystem/OutputSystem.h>

#include <cmath>

using DetectorMessage = talcs::NoteSynthesizerDetectorMessage;

static talcs::NoteSynthesizerDetectorMessage scores[] = {
    {0, DetectorMessage::Note(47, .5, DetectorMessage::NoteOn)},
    {0, DetectorMessage::Note(75, 1, DetectorMessage::NoteOn)},
    {2, DetectorMessage::Note(75, DetectorMessage::NoteOff)},
    {2, DetectorMessage::Note(66, .5, DetectorMessage::NoteOn)},
    {4, DetectorMessage::Note(66, DetectorMessage::NoteOff)},
    {4, DetectorMessage::Note(73, .7, DetectorMessage::NoteOn)},
    {6, DetectorMessage::Note(73, DetectorMessage::NoteOff)},
    {6, DetectorMessage::Note(71, 1, DetectorMessage::NoteOn)},
    {8, DetectorMessage::Note(71, DetectorMessage::NoteOff)},
    {8, DetectorMessage::Note(66, .5, DetectorMessage::NoteOn)},
    {10, DetectorMessage::Note(66, DetectorMessage::NoteOff)},
    {10, DetectorMessage::Note(73, .7, DetectorMessage::NoteOn)},
    {12, DetectorMessage::Note(47, DetectorMessage::NoteOff)},
    {12, DetectorMessage::Note(73, DetectorMessage::NoteOff)},

    {12, DetectorMessage::Note(49, .5, DetectorMessage::NoteOn)},
    {12, DetectorMessage::Note(75, 1, DetectorMessage::NoteOn)},
    {14, DetectorMessage::Note(75, DetectorMessage::NoteOff)},
    {14, DetectorMessage::Note(66, .5, DetectorMessage::NoteOn)},
    {15, DetectorMessage::Note(66, DetectorMessage::NoteOff)},
    {15, DetectorMessage::Note(76, 1, DetectorMessage::NoteOn)},
    {16, DetectorMessage::Note(76, DetectorMessage::NoteOff)},
    {16, DetectorMessage::Note(75, .7, DetectorMessage::NoteOn)},
    {18, DetectorMessage::Note(49, DetectorMessage::NoteOff)},
    {18, DetectorMessage::Note(75, DetectorMessage::NoteOff)},
    {18, DetectorMessage::Note(42, .5, DetectorMessage::NoteOn)},
    {18, DetectorMessage::Note(73, 1, DetectorMessage::NoteOn)},
    {24, DetectorMessage::Note(42, DetectorMessage::NoteOff)},
    {24, DetectorMessage::Note(73, DetectorMessage::NoteOff)},
    talcs::NoteSynthesizerDetectorMessage::Null,
};

static talcs::NoteSynthesizerDetectorMessage alternativeScores[] = {
    {0, DetectorMessage::Note(59, .3, DetectorMessage::NoteOn)},
    {0, DetectorMessage::Note(66, .3, DetectorMessage::NoteOn)},
    {0, DetectorMessage::Note(75, 1, DetectorMessage::NoteOn)},
    {4, DetectorMessage::Note(75, DetectorMessage::NoteOff)},
    {4, DetectorMessage::Note(73, .7, DetectorMessage::NoteOn)},
    {6, DetectorMessage::Note(73, DetectorMessage::NoteOff)},
    {6, DetectorMessage::Note(71, 1, DetectorMessage::NoteOn)},
    {10, DetectorMessage::Note(71, DetectorMessage::NoteOff)},
    {10, DetectorMessage::Note(73, .7, DetectorMessage::NoteOn)},
    {12, DetectorMessage::Note(73, DetectorMessage::NoteOff)},
    {12, DetectorMessage::Note(59, DetectorMessage::NoteOff)},
    {12, DetectorMessage::Note(66, DetectorMessage::NoteOff)},

    {12, DetectorMessage::Note(52, .3, DetectorMessage::NoteOn)},
    {12, DetectorMessage::Note(59, .3, DetectorMessage::NoteOn)},
    {12, DetectorMessage::Note(75, 1, DetectorMessage::NoteOn)},
    {15, DetectorMessage::Note(75, DetectorMessage::NoteOff)},
    {15, DetectorMessage::Note(76, 1, DetectorMessage::NoteOn)},
    {16, DetectorMessage::Note(76, DetectorMessage::NoteOff)},
    {16, DetectorMessage::Note(75, .7, DetectorMessage::NoteOn)},
    {18, DetectorMessage::Note(75, DetectorMessage::NoteOff)},
    {18, DetectorMessage::Note(73, 1, DetectorMessage::NoteOn)},
    {24, DetectorMessage::Note(73, DetectorMessage::NoteOff)},
    {24, DetectorMessage::Note(52, DetectorMessage::NoteOff)},
    {24, DetectorMessage::Note(59, DetectorMessage::NoteOff)},
    talcs::NoteSynthesizerDetectorMessage::Null,
};

/**
 * Just for fun :)
 */
static struct {
    bool hit = false;
    bool enabled = false;

    void handlePreviewStarted() {
        if (hit) {
            enabled = !enabled;
        } else {
            hit = true;
        }
    }

    void handlePreviewStopped() {
        hit = false;
    }

    const talcs::NoteSynthesizerDetectorMessage *selectScores() const {
        if (enabled) {
            return QRandomGenerator::global()->bounded(0, 2) ? scores : alternativeScores;
        }
        return scores;
    }
} easterEggHelper;

SettingPageSynthHelper::SettingPageSynthHelper(QObject *parent)
    : QObject(parent), m_adoptedScores(scores) {
}

SettingPageSynthHelper::~SettingPageSynthHelper() {
    m_testMixer.removeAllSources();
    AudioSystem::outputSystem()->context()->preMixer()->removeSource(&m_testMixer);
}

void SettingPageSynthHelper::initializePreview() {
    m_testSynthesizer.setDetector(this);
    m_testMixer.addSource(&m_testSynthesizer);
    // The preview keyboard is MIDI-driven and gets a synthesizer of its own.
    // Sharing the test mixer inherits the amplitude gain and the premixer
    // membership, so preview notes sound exactly like the preview score.
    m_previewMidiIntegrator.setStream(&m_previewMidiSynthesizer, false);
    m_testMixer.addSource(&m_previewMidiIntegrator);
    // The A4 setting is not exposed in the UI, so the preview always plays at
    // concert pitch. Setting it flushes the voices, so it happens once here
    // instead of on every key press.
    m_previewMidiSynthesizer.setFrequencyOfA(AudioSettings::MidiSynthesizerDefaults::FrequencyOfA);
    AudioSystem::outputSystem()->context()->preMixer()->addSource(&m_testMixer);
    connect(AudioSystem::outputSystem()->context(),
            &talcs::AbstractOutputContext::sampleRateChanged, this,
            [this] { updatePreviewParameters(); });
    updatePreviewParameters();
}

void SettingPageSynthHelper::updatePreviewParameters() {
    m_testSynthesizer.setGenerator(
        static_cast<talcs::NoteSynthesizer::Generator>(m_cachedGenerator));
    m_testMixer.setGain(talcs::Decibels::decibelsToGain(m_cachedAmplitude));
    m_testSynthesizer.setAttackTime(
        AudioHelpers::msecToSample(m_cachedAttackMsec, m_testSynthesizer.sampleRate()));
    m_testSynthesizer.setDecayTime(
        AudioHelpers::msecToSample(m_cachedDecayMsec, m_testSynthesizer.sampleRate()));
    m_testSynthesizer.setDecayRatio(m_cachedDecayRatio);
    m_testSynthesizer.setReleaseTime(
        AudioHelpers::msecToSample(m_cachedReleaseMsec, m_testSynthesizer.sampleRate()));
    emit previewConfigChanged();
}

void SettingPageSynthHelper::detectInterval(const qint64 intervalLength) {
    QMutexLocker locker(&m_mutex);
    if (m_currentScoreIndex == -2) {
        m_currentScoreIndex = -3;
        return;
    }
    if (m_currentScoreIndex == -1 && !isTestFinished) {
        isTestFinished = true;
        easterEggHelper.handlePreviewStopped();
        emit testFinished();
        return;
    }
    m_currentInterval =
        97.0 / 60.0 * 4.0 * static_cast<double>(intervalLength) / m_testMixer.sampleRate();
    m_currentPosition += m_currentInterval;
}

talcs::NoteSynthesizerDetectorMessage SettingPageSynthHelper::nextMessage() {
    QMutexLocker locker(&m_mutex);
    if (m_currentScoreIndex == -3) {
        m_currentScoreIndex = -1;
        return {0, talcs::NoteSynthesizerDetectorMessage::AllNotesOff};
    }
    if (m_currentScoreIndex < 0) {
        return talcs::NoteSynthesizerDetectorMessage::Null;
    }
    auto message = m_adoptedScores[m_currentScoreIndex];
    if (message.position == -1) {
        m_currentScoreIndex = -1;
        return talcs::NoteSynthesizerDetectorMessage::Null;
    }
    if (static_cast<double>(message.position) > m_currentPosition) {
        return talcs::NoteSynthesizerDetectorMessage::Null;
    }
    message.position = static_cast<qint64>(std::round(
        (static_cast<double>(message.position) - (m_currentPosition - m_currentInterval)) *
        m_testMixer.sampleRate() / (97.0 / 60.0 * 4.0)));
    message.note.frequency = talcs::MidiMessage::getMidiNoteInHertz(
        static_cast<int>(message.note.frequency),
        AudioSettings::MidiSynthesizerDefaults::FrequencyOfA);
    m_currentScoreIndex++;
    return message;
}

void SettingPageSynthHelper::toggleTestState(const bool enabled) {
    QMutexLocker locker(&m_mutex);
    if (enabled) {
        m_adoptedScores = easterEggHelper.selectScores();
        easterEggHelper.handlePreviewStarted();
        isTestFinished = false;
        m_currentPosition = 0;
        m_currentScoreIndex = 0;
    } else {
        m_currentScoreIndex = -2;
    }
}

void SettingPageSynthHelper::noteOn(const int key) {
    syncPreviewConfig();
    m_previewMidiIntegrator.messageCallback(talcs::MidiMessage::noteOn(1, key, 0.8f));
}

void SettingPageSynthHelper::noteOff(const int key) {
    m_previewMidiIntegrator.messageCallback(talcs::MidiMessage::noteOff(1, key));
}

void SettingPageSynthHelper::flushPreviewNotes() {
    // The queue only holds messages that are not in the audio thread yet, the
    // sounding voices live in the synthesizer.
    m_previewMidiIntegrator.flush();
    m_previewMidiSynthesizer.noteSynthesizer()->flush(true);
}

void SettingPageSynthHelper::syncPreviewConfig() {
    // Copy per press instead of mirroring every control: the score synthesizer is
    // kept in sync with settings and sample-rate changes.
    m_previewMidiSynthesizer.noteSynthesizer()->setConfig(m_testSynthesizer.config());
}
