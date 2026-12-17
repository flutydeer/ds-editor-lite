#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/MidiSystem.h"
#include "Modules/Audio/subsystem/OutputSystem.h"
#include "Modules/Audio/utils/SettingPagesSynthHelper.h"

#include <lite/GUI/Controls/SvsExpressionDoubleSpinBox.h>
#include <lite/GUI/Controls/SvsExpressionSpinBox.h>
#include <lite/GUI/Controls/SvsSeekbar.h>
#include <lite/History/HistoryManager.h>
#include <TalcsCore/AudioBuffer.h>
#include <TalcsDevice/AudioDevice.h>
#include <TalcsMidi/MidiNoteSynthesizer.h>

#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>

namespace {
    bool isSilent(const talcs::AudioBuffer &buffer) {
        for (int channel = 0; channel < buffer.channelCount(); ++channel) {
            for (qint64 sample = 0; sample < buffer.sampleCount(); ++sample) {
                if (buffer.sample(channel, sample) != 0.0f)
                    return false;
            }
        }
        return true;
    }
}

void ApplicationGuiTests::settingsSynthPreviewKeepsEnvelopeDurationsAcrossSampleRates() {
    auto *output = AudioSystem::outputSystem()->context();
    QVERIFY(!output->device() || !output->device()->isStarted());
    auto *mixer = output->preMixer();
    auto *midiSynth = AudioSystem::midiSystem()->synthesizer()->noteSynthesizer();
    const auto previousMidiConfig = midiSynth->config();
    const bool wasOpen = mixer->isOpen();
    const auto previousBufferSize = mixer->bufferSize();
    const auto previousSampleRate = mixer->sampleRate();
    const auto restoreOutput = qScopeGuard([&] {
        bool restored = true;
        if (wasOpen) {
            restored = mixer->open(previousBufferSize, previousSampleRate);
            if (restored)
                emit output->sampleRateChanged(previousSampleRate);
        } else {
            mixer->close();
        }
        midiSynth->setConfig(previousMidiConfig);
        QVERIFY2(restored, "The fixture must restore the original output mixer configuration");
    });
    constexpr qint64 blockSize = 256;
    QVERIFY(mixer->open(blockSize, 48000));
    const auto originalSources = mixer->sources();
    const auto before = context->m_coreRuntime->documentVersion();
    SVS::SeekBar amplitudeSlider;
    SVS::ExpressionDoubleSpinBox amplitude;
    amplitude.setRange(-96, 12);
    SVS::SeekBar attackSlider;
    SVS::ExpressionSpinBox attack;
    SVS::SeekBar decaySlider;
    SVS::ExpressionSpinBox decay;
    SVS::SeekBar sustainSlider;
    SVS::ExpressionSpinBox sustain;
    sustain.setRange(0, 100);
    sustainSlider.setRange(0, 100);
    SVS::SeekBar releaseSlider;
    SVS::ExpressionSpinBox release;
    QPushButton preview;
    {
        SettingPageSynthHelper helper;
        helper.m_cachedGenerator = talcs::NoteSynthesizer::Sine;
        helper.m_cachedAmplitude = -12;
        helper.m_cachedAttackMsec = 10;
        helper.m_cachedDecayMsec = 30;
        helper.m_cachedDecayRatio = 0.5;
        helper.m_cachedReleaseMsec = 20;
        helper.initialize(&amplitudeSlider, &amplitude, &attackSlider, &attack, &decaySlider,
                          &decay, &sustainSlider, &sustain, &releaseSlider, &release, &preview);
        QVERIFY(mixer->sources().contains(&helper.m_testMixer));
        QSignalSpy finished(&helper, &SettingPageSynthHelper::testFinished);
        talcs::AudioBuffer buffer(2, blockSize);
        const auto stopOnFailure = qScopeGuard([&] {
            helper.toggleTestState(false);
            if (helper.m_testMixer.isOpen()) {
                helper.m_testMixer.read(&buffer);
                helper.m_testMixer.read(&buffer);
            }
            helper.m_testSynthesizer.flush(true);
        });
        for (const auto rate : {48000.0, 96000.0}) {
            QVERIFY(mixer->open(blockSize, rate));
            // This is the notification emitted after the output graph adopts a new rate.
            emit output->sampleRateChanged(rate);
            QCOMPARE(helper.m_testMixer.sampleRate(), rate);
            QCOMPARE(helper.m_testSynthesizer.sampleRate(), rate);
            QCOMPARE(helper.m_testSynthesizer.attackTime(), qint64(rate * 0.010));
            QCOMPARE(helper.m_testSynthesizer.decayTime(), qint64(rate * 0.030));
            QCOMPARE(helper.m_testSynthesizer.releaseTime(), qint64(rate * 0.020));
            QCOMPARE(helper.m_testSynthesizer.decayRatio(), 0.5);
            const auto previousFinished = finished.count();
            helper.toggleTestState(true);
            QCOMPARE(helper.m_testMixer.read(&buffer), blockSize);
            bool hasSignal = false;
            for (int channel = 0; channel < buffer.channelCount(); ++channel) {
                for (qint64 sample = 0; sample < buffer.sampleCount(); ++sample) {
                    const auto value = buffer.sample(channel, sample);
                    QVERIFY(std::isfinite(value));
                    hasSignal |= value != 0.0f;
                }
            }
            QVERIFY(hasSignal);
            QCOMPARE(finished.count(), previousFinished);
            helper.toggleTestState(false);
        }
    }
    QCOMPARE(mixer->sources(), originalSources);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
}

void ApplicationGuiTests::previewKeyboardNotesReachTheSettingsMixer() {
    auto *output = AudioSystem::outputSystem()->context();
    QVERIFY(!output->device() || !output->device()->isStarted());
    auto *mixer = output->preMixer();
    const bool wasOpen = mixer->isOpen();
    const auto previousBufferSize = mixer->bufferSize();
    const auto previousSampleRate = mixer->sampleRate();
    const auto restoreOutput = qScopeGuard([&] {
        bool restored = true;
        if (wasOpen)
            restored = mixer->open(previousBufferSize, previousSampleRate);
        else
            mixer->close();
        QVERIFY2(restored, "The fixture must restore the original output mixer configuration");
    });
    constexpr qint64 blockSize = 256;
    QVERIFY(mixer->open(blockSize, 48000));
    const auto originalSources = mixer->sources();
    const auto before = context->m_coreRuntime->documentVersion();
    SVS::SeekBar amplitudeSlider;
    SVS::ExpressionDoubleSpinBox amplitude;
    amplitude.setRange(-96, 12);
    SVS::SeekBar attackSlider;
    SVS::ExpressionSpinBox attack;
    SVS::SeekBar decaySlider;
    SVS::ExpressionSpinBox decay;
    SVS::SeekBar sustainSlider;
    SVS::ExpressionSpinBox sustain;
    sustain.setRange(0, 100);
    sustainSlider.setRange(0, 100);
    SVS::SeekBar releaseSlider;
    SVS::ExpressionSpinBox release;
    QPushButton preview;
    {
        SettingPageSynthHelper helper;
        helper.m_cachedGenerator = talcs::NoteSynthesizer::Sine;
        helper.m_cachedAmplitude = 0;
        helper.m_cachedAttackMsec = 5;
        helper.m_cachedDecayMsec = 10;
        helper.m_cachedDecayRatio = 0.5;
        helper.m_cachedReleaseMsec = 10;
        helper.initialize(&amplitudeSlider, &amplitude, &attackSlider, &attack, &decaySlider,
                          &decay, &sustainSlider, &sustain, &releaseSlider, &release, &preview);
        talcs::AudioBuffer buffer(2, blockSize);
        const auto stopOnFailure = qScopeGuard([&] {
            helper.flushPreviewNotes();
            helper.m_testMixer.read(&buffer);
            helper.m_testMixer.read(&buffer);
        });
        QCOMPARE(helper.m_testMixer.read(&buffer), blockSize);
        QVERIFY(isSilent(buffer));

        // A key press has to sound through the same mixer that carries the
        // amplitude setting, without touching the preview score state.
        QVERIFY(helper.isTestFinished);
        helper.noteOn(60);
        bool hasSignal = false;
        for (auto block = 0; block < 8 && !hasSignal; ++block) {
            QCOMPARE(helper.m_testMixer.read(&buffer), blockSize);
            hasSignal = !isSilent(buffer);
        }
        QVERIFY(hasSignal);
        QVERIFY(helper.isTestFinished);
        helper.noteOff(60);
        // The configured release is 10 ms, so a handful of blocks has to bring
        // the synthesizer back to silence without any flush.
        for (auto block = 0; block < 8; ++block)
            QCOMPARE(helper.m_testMixer.read(&buffer), blockSize);
        QVERIFY(isSilent(buffer));
    }
    QCOMPARE(mixer->sources(), originalSources);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::previewKeyPressKeepsTheSoundingNoteUncut() {
    auto *output = AudioSystem::outputSystem()->context();
    QVERIFY(!output->device() || !output->device()->isStarted());
    auto *mixer = output->preMixer();
    const bool wasOpen = mixer->isOpen();
    const auto previousBufferSize = mixer->bufferSize();
    const auto previousSampleRate = mixer->sampleRate();
    const auto restoreOutput = qScopeGuard([&] {
        bool restored = true;
        if (wasOpen)
            restored = mixer->open(previousBufferSize, previousSampleRate);
        else
            mixer->close();
        QVERIFY2(restored, "The fixture must restore the original output mixer configuration");
    });
    constexpr qint64 blockSize = 256;
    QVERIFY(mixer->open(blockSize, 48000));
    const auto originalSources = mixer->sources();
    SVS::SeekBar amplitudeSlider;
    SVS::ExpressionDoubleSpinBox amplitude;
    amplitude.setRange(-96, 12);
    SVS::SeekBar attackSlider;
    SVS::ExpressionSpinBox attack;
    SVS::SeekBar decaySlider;
    SVS::ExpressionSpinBox decay;
    SVS::SeekBar sustainSlider;
    SVS::ExpressionSpinBox sustain;
    sustain.setRange(0, 100);
    sustainSlider.setRange(0, 100);
    SVS::SeekBar releaseSlider;
    SVS::ExpressionSpinBox release;
    QPushButton preview;
    {
        SettingPageSynthHelper helper;
        helper.m_cachedGenerator = talcs::NoteSynthesizer::Triangle;
        helper.m_cachedAmplitude = -9;
        helper.m_cachedAttackMsec = 10;
        helper.m_cachedDecayMsec = 1000;
        helper.m_cachedDecayRatio = 0.5;
        helper.m_cachedReleaseMsec = 50;
        helper.initialize(&amplitudeSlider, &amplitude, &attackSlider, &attack, &decaySlider,
                          &decay, &sustainSlider, &sustain, &releaseSlider, &release, &preview);
        talcs::AudioBuffer buffer(2, blockSize);
        QList<double> blockLevels;
        const auto readBlocks = [&](int count) {
            for (auto block = 0; block < count; ++block) {
                QCOMPARE(helper.m_testMixer.read(&buffer), blockSize);
                double energy = 0;
                for (qint64 sample = 0; sample < blockSize; ++sample) {
                    const auto value = buffer.sample(0, sample);
                    energy += value * value;
                }
                blockLevels.append(std::sqrt(energy / blockSize));
            }
        };

        helper.noteOn(60);
        readBlocks(40);
        QVERIFY(blockLevels.constLast() > 0.01);

        // A fast run releases one key and presses the next every ten
        // milliseconds. The release lasts fifty milliseconds, so the voices
        // overlap and the output never drops to silence. A key press that
        // rebuilds the synthesizer drops what is sounding instead, which is heard
        // as a click.
        const auto settleBlocks = blockLevels.size();
        for (int key = 61; key <= 83; ++key) {
            helper.noteOff(key - 1);
            helper.noteOn(key);
            readBlocks(2);
        }
        const auto quietest =
            *std::min_element(blockLevels.constBegin() + settleBlocks, blockLevels.constEnd());
        QVERIFY2(quietest > 0.01, qPrintable(QString::number(quietest)));

        helper.noteOff(83);
        readBlocks(40);
        QCOMPARE(blockLevels.constLast(), 0.0);
    }
    QCOMPARE(mixer->sources(), originalSources);
}

void ApplicationGuiTests::midiPreviewConfigSurvivesSampleRateChange() {
    auto *output = AudioSystem::outputSystem()->context();
    QVERIFY(!output->device() || !output->device()->isStarted());
    auto *mixer = output->preMixer();
    auto *midi = AudioSystem::midiSystem();
    auto *midiSynth = midi->synthesizer()->noteSynthesizer();
    const auto previousConfig = midiSynth->config();
    const bool wasOpen = mixer->isOpen();
    const auto previousBufferSize = mixer->bufferSize();
    const auto previousSampleRate = mixer->sampleRate();
    const auto restoreOutput = qScopeGuard([&] {
        bool restored = true;
        if (wasOpen)
            restored = mixer->open(previousBufferSize, previousSampleRate);
        else
            mixer->close();
        // Drop the previewed values again so other cases start from the settings.
        midi->applySynthesizerConfig(midi->generator(), midi->amplitudeDecibel(),
                                     midi->attackMsec(), midi->decayMsec(), midi->decayRatio(),
                                     midi->releaseMsec());
        QVERIFY2(restored, "The fixture must restore the original output mixer configuration");
    });
    constexpr qint64 blockSize = 256;
    QVERIFY(mixer->open(blockSize, 48000));

    // Unsaved values from the settings page, mirrored to the input chain.
    midi->applySynthesizerConfig(static_cast<int>(talcs::NoteSynthesizer::Triangle), -6.0, 720,
                                 12000, 0.35, 1200);
    QCOMPARE(midiSynth->attackTime(), qint64(48000 * 0.720));
    QCOMPARE(midiSynth->decayTime(), qint64(48000 * 12.0));
    QCOMPARE(midiSynth->releaseTime(), qint64(48000 * 1.2));

    // The audio page can change the rate while the MIDI page still holds those
    // values, so the durations have to be rebuilt from them, not from the
    // settings that the page has not committed yet.
    QVERIFY(mixer->open(blockSize, 96000));
    emit output->sampleRateChanged(96000.0);
    QCOMPARE(midiSynth->attackTime(), qint64(96000 * 0.720));
    QCOMPARE(midiSynth->decayTime(), qint64(96000 * 12.0));
    QCOMPARE(midiSynth->releaseTime(), qint64(96000 * 1.2));
}