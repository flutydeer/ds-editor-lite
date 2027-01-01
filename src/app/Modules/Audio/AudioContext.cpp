#include "AudioContext.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Dialogs/Base/MessageDialog.h"

#include "AudioGraph.h"
#include "TrackInferenceHandler.h"
#include <lite/ProjectModel/AppModel/AudioClip.h>

#include <QApplication>
#include <QFileInfo>
#include <QPointer>

#include <TalcsCore/MixerAudioSource.h>
#include <TalcsCore/PositionableMixerAudioSource.h>
#include <TalcsCore/Decibels.h>
#include <TalcsCore/TransportAudioSource.h>
#include <TalcsDevice/AbstractOutputContext.h>
#include <TalcsDevice/AudioSourcePlayback.h>
#include <TalcsDevice/AudioDevice.h>
#include <TalcsDspx/DspxTrackContext.h>
#include <TalcsDspx/DspxAudioClipContext.h>

#include <Modules/Audio/AudioSystem.h>
#include <Modules/Audio/subsystem/OutputSystem.h>
#include <Modules/Audio/subsystem/DeviceLocker.h>
#include <Modules/Audio/AudioSettings.h>

#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/LoopSettings.h>
#include "Model/AppStatus/AppStatus.h"
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include "utils/PseudoSingerConfigNotifier.h"

#include "UI/Controls/LevelMeterManager.h"
#include <QScopedValueRollback>

#define DEVICE_LOCKER                                                                              \
    DeviceLocker locker(AudioSystem::outputSystem()->context()->device())

double AudioContext::timeConversionSampleRate() const {
    if (m_pendingOutputSampleRate > 0)
        return m_pendingOutputSampleRate;
    return preMixer()->isOpen() ? preMixer()->sampleRate() : 48000.0;
}
qint64 AudioContext::tickToSample(const double tick) const {
    return Audio::Graph::samplePosition(m_model->timeline(), tick, timeConversionSampleRate());
}

double AudioContext::sampleToTick(const qint64 sample) const {
    const auto sr = timeConversionSampleRate();
    return m_model->timeline().msToTick(static_cast<double>(sample) / sr * 1000.0);
}

AudioContext::AudioContext(QObject *parent) : DspxProjectContext(parent), m_model(appModel) {
    SingletonRegistry::add(this);
    ObjectContext::bind(this);

    AudioSystem::outputSystem()->context()->preMixer()->addSource(preMixer());

    setTimeConverter([this](int tick) { return tickToSample(tick); });

    Audio::Graph::initializeFormats(*this);

    setBufferingReadAheadSize(AudioSettings::fileBufferingReadAheadSize());

    connect(transport(), &talcs::TransportAudioSource::positionAboutToChange, this,
            [this](const qint64 positionSample) {
                if (m_suppressTransportPositionReports) {
                    // Seek echoes keep arriving while playback stays stopped, so the
                    // episode is reported once, as a count, when the engine is resynced
                    ++m_droppedTransportReportCount;
                    return;
                }
                m_transportPositionFlag = false;
                // While the hold pins the engine at the start, clamp the over-the-block
                // position report (emitted before the hold engaged) back to the start
                // point. The window spans a few blocks to tolerate startup bursts; far
                // moves (seeking during the wait) pass through unchanged
                const qint64 reported =
                    m_snapToStartSample && positionSample >= m_transportStartSample &&
                            positionSample - m_transportStartSample <=
                                4 * transport()->bufferSize()
                        ? m_transportStartSample
                        : positionSample;
                // A block can end exactly at the exclusive loop boundary. The transport
                // wraps on its next read, but the playhead already belongs at the start.
                const auto [loopStart, loopEnd] = transport()->loopingRange();
                const bool wrap = playbackController->playbackStatus() == Playing &&
                                  loopStart >= 0 && loopEnd > loopStart && reported == loopEnd;
                playbackController->setPosition(sampleToTick(wrap ? loopStart : reported));
                m_transportPositionFlag = true;
            });

    connect(transport(), &talcs::TransportAudioSource::playbackStatusChanged, this,
            [this](auto status) {
                // A queued pause acknowledgment may arrive after playback has resumed.
                if (status != talcs::TransportAudioSource::Paused ||
                    transport()->playbackStatus() != talcs::TransportAudioSource::Paused)
                    return;
                if (playbackController->playbackStatus() == PlaybackGlobal::Playing) {
                    playbackController->pause();
                } else if (playbackController->playbackStatus() == PlaybackGlobal::Stopped &&
                           AudioSettings::playheadBehavior() == ReturnToStart) {
                    playbackController->setPosition(playbackController->lastPosition());
                }
            });

    connect(transport(), &talcs::TransportAudioSource::bufferingCounterChanged, this,
            [this](const int counter) {
                // When playback starts, the engine consumes one audio block before the
                // synthesis wait freezes it, and the advanced position gets reported.
                // Never roll the transport position back while held: setPosition
                // propagates setNextReadPosition through the graph, making series
                // re-evaluate buffering and even release an already-zeroed counter
                // (debug assertion). So when the hold engages within one block of the
                // start, only flag it to clamp the over-the-block reports for display;
                // once buffering releases, the engine resumes from the held position
                // and the skipped block is the silence heard during the wait
                if (counter > 0) {
                    if (m_transportStartSample >= 0 &&
                        playbackController->position() <=
                            sampleToTick(m_transportStartSample + transport()->bufferSize()))
                        m_snapToStartSample = true;
                } else {
                    m_snapToStartSample = false;
                }
                playbackController->setEngineBuffering(counter > 0);
            });

    connect(playbackController, &PlaybackController::playbackStatusChanged, this,
            &AudioContext::handlePlaybackStatusChanged);
    connect(playbackController, &PlaybackController::positionChanged, this,
            &AudioContext::handlePlaybackPositionChanged);
    playbackController->setPlaybackStartGuard([this] { return ensurePlaybackDeviceStarted(); });

    connect(appModel, &AppModel::modelChanged, this, [this] {
        DEVICE_LOCKER;
        handleModelChanged();
        handleMasterControlChanged(appModel->masterControl());
        // Reapply loop settings after model change
        updateLoopingRange();
    });
    connect(appModel, &AppModel::trackChanged, this,
            [this](const AppModel::TrackChangeType type, const int index, Track *track) {
                DEVICE_LOCKER;
                switch (type) {
                    case AppModel::Insert:
                        handleTrackInserted(index, track);
                        break;
                    case AppModel::Remove:
                        handleTrackRemoved(index, track);
                        break;
                }
            });
    connect(appModel, &AppModel::trackMoved, this,
            [this](const qsizetype from, const qsizetype to) {
                DEVICE_LOCKER;
                handleTrackMoved(static_cast<int>(from), static_cast<int>(to));
            });

    connect(appModel, &AppModel::timelineChanged, this, [this] {
        DEVICE_LOCKER;
        handleTimeChanged();
        handlePlaybackPositionChanged(playbackController->position());
        // The loop sample range depends on the tempo map
        updateLoopingRange();
    });

    connect(appModel, &AppModel::masterControlChanged, this, [this](const TrackControl &control) {
        DEVICE_LOCKER;
        handleMasterControlChanged(control);
    });

    const auto services = SingletonRegistry::current();
    const auto stopPlayback = [services] {
        const SingletonRegistry::Scope scope(services);
        playbackController->stop();
    };
    connect(AudioSystem::outputSystem()->context(),
            &talcs::AbstractOutputContext::bufferSizeChanged, this, stopPlayback);

    connect(AudioSystem::outputSystem()->context(),
            &talcs::AbstractOutputContext::sampleRateChanged, this,
            [this, services](double sampleRate) {
                const SingletonRegistry::Scope scope(services);
                DEVICE_LOCKER;
                // The output announces the new rate before reopening its mixer.
                const QScopedValueRollback changingRate(m_pendingOutputSampleRate, sampleRate);
                handleTimeChanged();
                // The loop sample range depends on the sample rate
                updateLoopingRange();
                playbackController->stop();
            });

    connect(AudioSystem::outputSystem()->context(), &talcs::AbstractOutputContext::deviceChanged,
            this, stopPlayback);

    connect(AudioSystem::outputSystem(), &AbstractOutputSystem::fileBufferingReadAheadSizeChanged,
            this, &AudioContext::setBufferingReadAheadSize);

    // Connect loop settings changes to transport
    connect(appStatus, &AppStatus::loopSettingsChanged, this, [this](const LoopSettings &settings) {
        updateLoopingRange();
        if (settings.enabled) {
            auto currentPos = playbackController->position();
            if (currentPos < settings.start || currentPos >= settings.end()) {
                playbackController->setPosition(settings.start);
            }
        }
    });

    m_masterLevelMeterValueL = std::make_shared<talcs::SmoothedFloat>(-96);
    m_masterLevelMeterValueR = std::make_shared<talcs::SmoothedFloat>(-96);
    m_masterLevelMeterValueL->setRampLength(m_levelMeterRampLength);
    m_masterLevelMeterValueR->setRampLength(m_levelMeterRampLength);
    auto trackControlMixer = masterControlMixer();
    trackControlMixer->setLevelMeterChannelCount(2);
    connect(trackControlMixer, &talcs::PositionableMixerAudioSource::levelMetered, this,
            [trackControlMixer, this](QVector<float> values) {
                if (masterTrackMixer()->isMutedBySoloSetting(trackControlMixer))
                    values = {0, 0};
                auto dBL = static_cast<float>(talcs::Decibels::gainToDecibels(values[0]));
                auto dBR = static_cast<float>(talcs::Decibels::gainToDecibels(values[1]));
                updateSmoothedValue(m_masterLevelMeterValueL, dBL);
                updateSmoothedValue(m_masterLevelMeterValueR, dBR);
            });

    m_levelMeterTimer = new QTimer(this);
    m_levelMeterTimer->setSingleShot(true);
    connect(m_levelMeterTimer, &QTimer::timeout, this, &AudioContext::tickLevelMeters);

    new PseudoSingerConfigNotifier(this);
}

AudioContext::~AudioContext() {
    playbackController->setPlaybackStartGuard({});
    AudioSystem::outputSystem()->context()->preMixer()->removeSource(preMixer());
    SingletonRegistry::remove<AudioContext>();
}

AudioContext *AudioContext::instance() {
    return SingletonRegistry::instance<AudioContext>();
}

void AudioContext::setExporting(bool exporting) {
    if (m_exporting == exporting)
        return;
    m_exporting = exporting;
    emit exportingChanged(exporting);
}

Track *AudioContext::getTrackFromContext(const talcs::DspxTrackContext *trackContext) const {
    Q_UNUSED(this)
    return trackContext->data().value<Track *>();
}

auto AudioContext::getAudioClipFromContext(
    const talcs::DspxAudioClipContext *audioClipContext) const -> AudioClip * {
    Q_UNUSED(this)
    return audioClipContext->data().value<AudioClip *>();
}

talcs::DspxTrackContext *AudioContext::getContextFromTrack(Track *trackModel) const {
    return m_trackModelDict.value(trackModel);
}

talcs::DspxAudioClipContext *
    AudioContext::getContextFromAudioClip(AudioClip *audioClipModel) const {
    return m_audioClipModelDict.value(audioClipModel);
}

void AudioContext::handlePanSliderMoved(Track *track, const double pan) const {
    if (auto *target = getContextFromTrack(track))
        target->controlMixer()->setPan(static_cast<float>(pan));
}

void AudioContext::handleGainSliderMoved(Track *track, const double gain) const {
    if (auto *target = getContextFromTrack(track))
        target->controlMixer()->setGain(talcs::Decibels::decibelsToGain(gain));
}

void AudioContext::handleMasterPanSliderMoved(const double pan) const {
    masterControlMixer()->setPan(static_cast<float>(pan));
}

void AudioContext::handleMasterGainSliderMoved(const double gain) const {
    masterControlMixer()->setGain(talcs::Decibels::decibelsToGain(gain));
}

void AudioContext::resetDocumentScopedState() {
    DEVICE_LOCKER;
    // Suppression engages before the pause and the seek below, because both answer
    // with a block-aligned report of their own and the previous document may still
    // deliver stale ones. Dropping them keeps the playhead on tick 0 until playback
    // starts again.
    m_suppressTransportPositionReports = true;
    m_droppedTransportReportCount = 0;
    transport()->pause();
    transport()->setPosition(0);
    m_transportStartSample = -1;
    m_snapToStartSample = false;
    m_lastStatus = PlaybackGlobal::Stopped;
    m_transportPositionFlag = true;
}

void AudioContext::handlePlaybackStatusChanged(const PlaybackStatus status) {
    switch (status) {
        case Stopped:
            transport()->pause();
            // An already paused transport emits no further state change when stopped.
            if (transport()->playbackStatus() == talcs::TransportAudioSource::Paused &&
                AudioSettings::playheadBehavior() == ReturnToStart)
                playbackController->setPosition(playbackController->lastPosition());
            break;
        case Playing:
            if (!m_levelMeterActive) {
                m_levelMeterActive = true;
                m_levelMeterTickTime.start();
                tickLevelMeters();
            }
            if (m_lastStatus == Stopped) {
                if (AudioSettings::playheadBehavior() == KeepAtCurrentButPlayFromStart)
                    playbackController->setPosition(playbackController->lastPosition());
                else
                    playbackController->setLastPosition(playbackController->position());
            }
            {
                auto loopSettings = appStatus->loopSettings.get();
                if (loopSettings.enabled) {
                    auto pos = playbackController->position();
                    if (pos < loopSettings.start || pos >= loopSettings.end())
                        playbackController->setPosition(loopSettings.start);
                }
            }
            if (m_suppressTransportPositionReports) {
                // Reports were dropped since the document was replaced, so the engine
                // may still sit on a stale block boundary. Resume from the position the
                // controller holds before the transport starts reading again.
                m_suppressTransportPositionReports = false;
                transport()->setPosition(tickToSample(playbackController->position()));
                qDebug() << "AudioContext: resynced the engine to" << playbackController->position()
                         << "after dropping" << m_droppedTransportReportCount
                         << "transport reports";
                m_droppedTransportReportCount = 0;
            }
            m_transportStartSample = transport()->position();
            m_snapToStartSample = false;
            transport()->play();
            break;
        case Paused:
            transport()->pause();
            break;
    }
    m_lastStatus = status;
}

bool AudioContext::ensurePlaybackDeviceStarted() const {
    const auto outputContext = AudioSystem::outputSystem()->context();
    const auto device = outputContext->device();
    if (device && device->isOpen() &&
        (device->isStarted() || device->start(outputContext->playback()))) {
        return true;
    }
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const bool interactive = runtime && runtime->dispatcher().currentInvocationSource() ==
                                           Automation::InvocationSource::TrustedGui;
    if (interactive && qobject_cast<QApplication *>(QCoreApplication::instance())) {
        MessageDialog error({}, tr("Cannot open audio device!"));
        error.setStatusIcon(MessageDialog::StatusIcon::Critical);
        error.addButton(MessageDialog::standardButtonText("OK"), 0,
                        DialogCommand::AcceptRole);
        error.exec();
    } else {
        qWarning("Cannot open audio device");
    }
    return false;
}

void AudioContext::handlePlaybackPositionChanged(const double positionTick) const {
    if (m_transportPositionFlag)
        transport()->setPosition(tickToSample(positionTick));
    // Stop playback once the playhead passes the end of the project (the last
    // clip's end). Only act while actually playing so that scrubbing the
    // playhead never fires a spurious stop.
    if (playbackController->playbackStatus() != PlaybackGlobal::Playing)
        return;
    const auto &loop = appStatus->loopSettings.get();
    if (loop.enabled && loop.length > 0 && positionTick <= loop.end())
        return;
    const int projectEndTick = appModel->projectLengthInTicks();
    if (projectEndTick > 0 && positionTick >= projectEndTick)
        playbackController->stop();
}

void AudioContext::tickLevelMeters() {
    const auto status = playbackController->playbackStatus();
    const bool notPlaying = status != Playing;

    auto addTrackLevels = [&](const Track *track) {
        if (!m_trackLevelMeterValue.contains(track))
            return;
        auto &pair = m_trackLevelMeterValue[track];
        if (notPlaying && (pair.first->targetValue() > -96 || pair.second->targetValue() > -96)) {
            pair.first->setTargetValue(-96);
            pair.second->setTargetValue(-96);
        }
        auto dBL = static_cast<double>(pair.first->nextValue());
        auto dBR = static_cast<double>(pair.second->nextValue());
        if (auto mgr = AppContext::instance<LevelMeterManager>())
            if (auto vm = mgr->viewModelForTrack(track))
                vm->setLevels(dBL, dBR);
    };

    for (const auto track : appModel->tracks())
        addTrackLevels(track);

    if (notPlaying && m_masterLevelMeterValueL) {
        if (m_masterLevelMeterValueL->targetValue() > -96) {
            m_masterLevelMeterValueL->setTargetValue(-96);
            m_masterLevelMeterValueR->setTargetValue(-96);
        }
    }
    auto masterDBL = static_cast<double>(m_masterLevelMeterValueL->nextValue());
    auto masterDBR = static_cast<double>(m_masterLevelMeterValueR->nextValue());
    if (auto mgr = AppContext::instance<LevelMeterManager>())
        if (auto vm = mgr->masterViewModel())
            vm->setLevels(masterDBL, masterDBR);

    if (notPlaying) {
        bool allAtFloor = true;
        for (auto it = m_trackLevelMeterValue.constBegin(); it != m_trackLevelMeterValue.constEnd();
             ++it) {
            if (it->first->currentValue() > -96 || it->second->currentValue() > -96) {
                allAtFloor = false;
                break;
            }
        }
        if (allAtFloor && m_masterLevelMeterValueL &&
            m_masterLevelMeterValueL->currentValue() <= -96) {
            m_levelMeterActive = false;
            return;
        }
    }

    qint64 elapsed = m_levelMeterTickTime.elapsed();
    m_levelMeterTickTime.start();
    int delay = qMax(0, 8 - static_cast<int>(elapsed));
    m_levelMeterTimer->start(delay);
}

void AudioContext::handleModelChanged() {
    auto oldTrackContexts = tracks();
    for (int i = static_cast<int>(oldTrackContexts.size()) - 1; i >= 0; i--) {
        handleTrackRemoved(i, getTrackFromContext(oldTrackContexts[i]));
    }
    auto newTracks = appModel->tracks();
    for (int i = 0; i < newTracks.size(); i++) {
        handleTrackInserted(i, newTracks[i]);
    }
}

void AudioContext::handleTrackInserted(const int index, Track *track) {
    const auto trackContext = addTrack(index);
    trackContext->setData(QVariant::fromValue(track));
    m_trackModelDict.insert(track, trackContext);

    handleTrackControlChanged(track);
    for (const auto clip : track->clips()) {
        if (clip->clipType() != Clip::Audio)
            continue;
        handleClipInserted(track, clip->id(), dynamic_cast<AudioClip *>(clip));
    }

    connect(track, &Track::propertyChanged, this, [track, this] {
        DEVICE_LOCKER;
        handleTrackControlChanged(track);
    });

    connect(track, &Track::clipChanged, this,
            [track, this](const Track::ClipChangeType type, Clip *clip) {
                if (clip->clipType() != Clip::Audio)
                    return;
                DEVICE_LOCKER;
                switch (type) {
                    case Track::Inserted:
                        handleClipInserted(track, clip->id(), static_cast<AudioClip *>(clip));
                        break;
                    case Track::Removed:
                        handleClipRemoved(track, clip->id(), static_cast<AudioClip *>(clip));
                        break;
                }
            });

    m_trackLevelMeterValue[track] = {std::make_shared<talcs::SmoothedFloat>(-96),
                                     std::make_shared<talcs::SmoothedFloat>(-96)};
    m_trackLevelMeterValue[track].first->setRampLength(m_levelMeterRampLength);
    m_trackLevelMeterValue[track].second->setRampLength(m_levelMeterRampLength);
    auto trackControlMixer = trackContext->controlMixer();
    trackControlMixer->setLevelMeterChannelCount(2);
    connect(trackControlMixer, &talcs::PositionableMixerAudioSource::levelMetered, this,
            [track, trackControlMixer, this](QVector<float> values) {
                if (!m_trackLevelMeterValue.contains(track))
                    return;
                if (masterTrackMixer()->isMutedBySoloSetting(trackControlMixer))
                    values = {0, 0};
                const auto dBL = static_cast<float>(talcs::Decibels::gainToDecibels(values[0]));
                const auto dBR = static_cast<float>(talcs::Decibels::gainToDecibels(values[1]));
                updateSmoothedValue(m_trackLevelMeterValue[track].first, dBL);
                updateSmoothedValue(m_trackLevelMeterValue[track].second, dBR);
            });

    m_trackInferDict.insert(track, new TrackInferenceHandler(trackContext, track));
}

void AudioContext::handleTrackRemoved(const int index, Track *track) {
    for (const auto clip : track->clips()) {
        if (clip->clipType() != Clip::Audio)
            continue;
        handleClipRemoved(track, clip->id(), static_cast<AudioClip *>(clip));
    }
    disconnect(track, nullptr, this, nullptr);
    removeTrack(index);
    m_trackInferDict.remove(track);
    m_trackModelDict.remove(track);
    m_trackLevelMeterValue.remove(track);
}

void AudioContext::handleTrackMoved(const int from, const int to) {
    const auto trackCount = tracks().size();
    if (from == to || from < 0 || from >= trackCount || to < 0 || to >= trackCount)
        return;

    // talcs uses the insertion index before removal. AppModel uses the final index.
    const auto destination = to > from ? to + 1 : to;
    talcs::DspxProjectContext::moveTrack(from, 1, destination);
}

void AudioContext::handleMasterControlChanged(const TrackControl &control) const {
    Audio::Graph::setControl(masterControlMixer(), control);
}

void AudioContext::handleTrackControlChanged(Track *track) const {
    Audio::Graph::setTrackControl(getContextFromTrack(track), track->control());
}

void AudioContext::handleClipInserted(Track *track, const int id, AudioClip *audioClip) {
    const auto trackContext = getContextFromTrack(track);
    const auto audioClipContext = trackContext->addAudioClip(id);
    m_audioClipModelDict.insert(audioClip, audioClipContext);

    handleClipPropertyChanged(audioClip);

    connect(audioClip, &Clip::propertyChanged, this, [audioClip, this] {
        DEVICE_LOCKER;
        handleClipPropertyChanged(audioClip);
    });
    connect(audioClip, &AudioClip::sourceChanged, this, [audioClip, this] {
        DEVICE_LOCKER;
        handleClipPropertyChanged(audioClip, true);
    });
    const QPointer<AudioClip> guardedAudioClip(audioClip);
    connect(
        audioClip, &AudioClip::pathStatusChanged, this,
        [guardedAudioClip, this] {
            if (!guardedAudioClip)
                return;
            DEVICE_LOCKER;
            const auto context = getContextFromAudioClip(guardedAudioClip.data());
            if (!context)
                return;
            context->controlMixer()->setSilentFlags(
                shouldSilenceAudioClip(guardedAudioClip.data()) ? -1 : 0);
        },
        Qt::QueuedConnection);
}

void AudioContext::handleClipRemoved(Track *track, const int id, AudioClip *audioClip) {
    disconnect(audioClip, nullptr, this, nullptr);
    const auto trackContext = getContextFromTrack(track);
    trackContext->removeAudioClip(id);
    m_audioClipModelDict.remove(audioClip);
    m_loadedContentPaths.remove(audioClip);
    m_unloadableAudioClips.remove(audioClip);
}

void AudioContext::handleClipPropertyChanged(AudioClip *audioClip, const bool forceSourceReload) {
    const auto audioClipContext = getContextFromAudioClip(audioClip);
    if (!audioClipContext)
        return;

    Audio::Graph::positionAudioClip(audioClipContext, *audioClip, m_model->timeline());

    audioClipContext->controlMixer()->setGain(talcs::Decibels::decibelsToGain(audioClip->gain()));
    audioClipContext->controlMixer()->setSilentFlags(shouldSilenceAudioClip(audioClip) ? -1 : 0);

    const bool shouldReloadSource =
        forceSourceReload || (!m_unloadableAudioClips.contains(audioClip) &&
                              audioClip->path() != m_loadedContentPaths.value(audioClip));
    if (shouldReloadSource) {
        const QFileInfo audioFile(audioClip->path());
        if (!audioFile.isAbsolute() || !audioFile.isFile()) {
            m_unloadableAudioClips.insert(audioClip);
            audioClipContext->controlMixer()->setSilentFlags(-1);
            return;
        }
        if (!Audio::Graph::loadAudioClip(audioClipContext, *audioClip)) {
            m_unloadableAudioClips.insert(audioClip);
            audioClipContext->controlMixer()->setSilentFlags(-1);
            if (auto *runtime = AppContext::instance<Automation::CoreRuntime>()) {
                runtime->project().setAudioClipPathStatus(
                    {.expected = runtime->documentVersion(),
                     .source = Automation::InvocationSource::TrustedGui},
                    Automation::ClipId(audioClip->id()),
                    Automation::audioAssetSnapshotDto(*audioClip), AudioClip::PathStatus::Missing);
            }
        } else {
            m_loadedContentPaths.insert(audioClip, audioClip->path());
            m_unloadableAudioClips.remove(audioClip);
            audioClipContext->controlMixer()->setSilentFlags(shouldSilenceAudioClip(audioClip) ? -1
                                                                                               : 0);
        }
    }
}

bool AudioContext::shouldSilenceAudioClip(const AudioClip *audioClip) const {
    return !audioClip || audioClip->mute() ||
           audioClip->pathStatus() == AudioClip::PathStatus::Missing ||
           m_unloadableAudioClips.contains(audioClip);
}

void AudioContext::handleTimeChanged() const {
    for (int i = 0; i < 4; i++)
        PseudoSingerConfigNotifier::notify(i);
    // The compensation triplet depends on the tempo map, so re-derive it
    // instead of just re-converting the stale ticks stored inside talcs
    for (auto it = m_audioClipModelDict.constBegin(); it != m_audioClipModelDict.constEnd(); ++it)
        Audio::Graph::positionAudioClip(it.value(), *it.key(), m_model->timeline());
    for (const auto *track : m_trackInferDict)
        track->updateTimeRanges();
}

void AudioContext::updateLoopingRange() const {
    const auto &settings = appStatus->loopSettings.get();
    if (settings.enabled)
        transport()->setLoopingRange(tickToSample(settings.start), tickToSample(settings.end()));
    else
        transport()->setLoopingRange(-1, -1);
}

void AudioContext::updateSmoothedValue(std::shared_ptr<talcs::SmoothedFloat> &sm, float dBL) {
    if (dBL < sm->currentValue())
        sm->setTargetValue(dBL);
    else
        sm->setCurrentAndTargetValue(dBL);
}
