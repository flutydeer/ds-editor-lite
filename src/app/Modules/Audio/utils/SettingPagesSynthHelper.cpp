#include "SettingPagesSynthHelper.h"

#include <QCoreApplication>
#include <QRandomGenerator>

#include <TalcsCore/Decibels.h>
#include <TalcsMidi/MidiMessage.h>

#include "Utils/Decibellinearizer.h"
#include <lite/GUI/Controls/SvsSeekbar.h>
#include <lite/GUI/Controls/SvsExpressionSpinBox.h>
#include <lite/GUI/Controls/SvsExpressionDoubleSpinBox.h>

#include <Modules/Audio/utils/AudioHelpers.h>
#include <Modules/Audio/AudioSettings.h>
#include <Modules/Audio/AudioSystem.h>
#include <Modules/Audio/subsystem/OutputSystem.h>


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

    QString selectTooltip() const {
        if (enabled) {
            return QRandomGenerator::global()->bounded(0, 2)
                       ? QCoreApplication::translate("Audio::Internal::SettingPageSynthHelper",
                                                     "Why did you play ...?!")
                       : QCoreApplication::translate("Audio::Internal::SettingPageSynthHelper",
                                                     "I'll put an end to it.");
        }
        return {};
    }
} easterEggHelper;

SettingPageSynthHelper::SettingPageSynthHelper(QObject *parent)
    : QObject(parent), m_adoptedScores(scores) {
}

SettingPageSynthHelper::~SettingPageSynthHelper() {
    m_testMixer.removeAllSources();
    AudioSystem::outputSystem()->context()->preMixer()->removeSource(&m_testMixer);
}

void SettingPageSynthHelper::setGenerator(const int generator) {
    m_cachedGenerator = generator;
    m_testSynthesizer.setGenerator(static_cast<talcs::NoteSynthesizer::Generator>(generator));
    Q_EMIT previewConfigChanged();
}

void SettingPageSynthHelper::initialize(
    SVS::SeekBar *amplitudeSlider, SVS::ExpressionDoubleSpinBox *amplitudeSpinBox,
    SVS::SeekBar *attackSlider, SVS::ExpressionSpinBox *attackSpinBox, SVS::SeekBar *decaySlider,
    SVS::ExpressionSpinBox *decaySpinBox, SVS::SeekBar *decayRatioSlider,
    SVS::ExpressionSpinBox *decayRatioSpinBox, SVS::SeekBar *releaseSlider,
    SVS::ExpressionSpinBox *releaseSpinBox, QWidget *previewButton) {

    connect(amplitudeSlider, &SVS::SeekBar::valueChanged, this, [=](const double value) {
        amplitudeSpinBox->setValue(DecibelLinearizer::linearValueToDecibel(value));
    });
    connect(amplitudeSpinBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [amplitudeSlider, this](const double decibel) {
                QSignalBlocker o(amplitudeSlider);
                m_cachedAmplitude = decibel;
                amplitudeSlider->setValue(DecibelLinearizer::decibelToLinearValue(decibel));
                m_testMixer.setGain(talcs::Decibels::decibelsToGain(decibel));
                Q_EMIT previewConfigChanged();
            });
    connect(attackSlider, &SVS::SeekBar::valueChanged, attackSpinBox, &QSpinBox::setValue);
    connect(attackSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [attackSlider, this](const int value) {
                QSignalBlocker o(attackSlider);
                m_cachedAttackMsec = value;
                attackSlider->setValue(value);
                m_testSynthesizer.setAttackTime(
                    AudioHelpers::msecToSample(value, m_testSynthesizer.sampleRate()));
                Q_EMIT previewConfigChanged();
            });
    connect(decaySlider, &SVS::SeekBar::valueChanged, decaySpinBox, &QSpinBox::setValue);
    connect(decaySpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [decaySlider, this](const int value) {
                QSignalBlocker o(decaySlider);
                m_cachedDecayMsec = value;
                decaySlider->setValue(value);
                m_testSynthesizer.setDecayTime(
                    AudioHelpers::msecToSample(value, m_testSynthesizer.sampleRate()));
                Q_EMIT previewConfigChanged();
            });
    connect(decayRatioSlider, &SVS::SeekBar::valueChanged, decayRatioSpinBox, &QSpinBox::setValue);
    connect(decayRatioSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [decayRatioSlider, this](const int percent) {
                QSignalBlocker o(decayRatioSlider);
                m_cachedDecayRatio = percent / 100.0;
                decayRatioSlider->setValue(percent);
                m_testSynthesizer.setDecayRatio(m_cachedDecayRatio);
                Q_EMIT previewConfigChanged();
            });
    connect(releaseSlider, &SVS::SeekBar::valueChanged, releaseSpinBox, &QSpinBox::setValue);
    connect(releaseSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [releaseSlider, this](const int value) {
                QSignalBlocker o(releaseSlider);
                m_cachedReleaseMsec = value;
                releaseSlider->setValue(value);
                m_testSynthesizer.setReleaseTime(
                    AudioHelpers::msecToSample(value, m_testSynthesizer.sampleRate()));
                Q_EMIT previewConfigChanged();
            });
    connect(AudioSystem::outputSystem()->context(),
            &talcs::AbstractOutputContext::sampleRateChanged, this,
            [attackSpinBox, decaySpinBox, releaseSpinBox, this](const double sampleRate) {
                m_testSynthesizer.setAttackTime(
                    AudioHelpers::msecToSample(attackSpinBox->value(), sampleRate));
                m_testSynthesizer.setDecayTime(
                    AudioHelpers::msecToSample(decaySpinBox->value(), sampleRate));
                m_testSynthesizer.setReleaseTime(
                    AudioHelpers::msecToSample(releaseSpinBox->value(), sampleRate));
            });

    amplitudeSpinBox->setValue(m_cachedAmplitude);
    attackSpinBox->setValue(m_cachedAttackMsec);
    decaySpinBox->setValue(m_cachedDecayMsec);
    decayRatioSpinBox->setValue(qRound(m_cachedDecayRatio * 100));
    releaseSpinBox->setValue(m_cachedReleaseMsec);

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

    if (previewButton) {
        connect(this, &SettingPageSynthHelper::testFinished, previewButton,
                [=] { previewButton->setToolTip(easterEggHelper.selectTooltip()); });
    }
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
    // already kept in sync by the page's widgets, sample-rate changes included.
    m_previewMidiSynthesizer.noteSynthesizer()->setConfig(m_testSynthesizer.config());
}
