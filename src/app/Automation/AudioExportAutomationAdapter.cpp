#include "AudioExportAutomationAdapter.h"
#include "AppContext.h"
#include "CoreRuntime.h"

#include "Controller/AudioDecodingController.h"
#include "Modules/Audio/AudioContext.h"
#include "Modules/Audio/AudioExporter.h"
#include "Modules/Audio/AudioGraph.h"
#include "Modules/Inference/InferController.h"
#include "Modules/Inference/InferPipeline.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>

#include <QDir>
#include <QHash>
#include <QPointer>
#include <QScopeGuard>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <utility>

namespace Automation {

    AudioExportConfigDto toAutomationDto(const Audio::AudioExporterConfig &config) {
        return {
            .fileName = config.fileName(),
            .fileDirectory = config.fileDirectory(),
            .fileType = static_cast<int>(config.fileType()),
            .mono = config.formatMono(),
            .formatOption = config.formatOption(),
            .formatQuality = config.formatQuality(),
            .formatCompression = config.formatCompression(),
            .formatBitrate = config.formatBitrate(),
            .sampleRate = config.formatSampleRate(),
            .mixingOption = static_cast<int>(config.mixingOption()),
            .muteSoloEnabled = config.isMuteSoloEnabled(),
            .sourceOption = static_cast<int>(config.sourceOption()),
            .sources = config.source(),
            .timeRange = static_cast<int>(config.timeRange()),
        };
    }

    Audio::AudioExporterConfig fromAutomationDto(const AudioExportConfigDto &config) {
        Audio::AudioExporterConfig result;
        result.setFileName(config.fileName);
        result.setFileDirectory(config.fileDirectory);
        result.setFileType(static_cast<Audio::AudioExporterConfig::FileType>(config.fileType));
        result.setFormatMono(config.mono);
        result.setFormatOption(config.formatOption);
        result.setFormatQuality(config.formatQuality);
        result.setFormatCompression(config.formatCompression);
        result.setFormatBitrate(config.formatBitrate);
        result.setFormatSampleRate(config.sampleRate);
        result.setMixingOption(
            static_cast<Audio::AudioExporterConfig::MixingOption>(config.mixingOption));
        result.setMuteSoloEnabled(config.muteSoloEnabled);
        result.setSourceOption(
            static_cast<Audio::AudioExporterConfig::SourceOption>(config.sourceOption));
        result.setSource(config.sources);
        result.setTimeRange(static_cast<Audio::AudioExporterConfig::TimeRange>(config.timeRange));
        return result;
    }

    class AudioExportJobAdapter final : public QObject, public IAudioExportJob {
    public:
        AudioExportJobAdapter(AppModel *model, QString projectPath, AudioExportConfigDto config)
            : m_model(model), m_audioContext(AudioContext::instance()),
              m_exporter(std::make_unique<Audio::AudioExporter>(nullptr)) {
            m_config = std::move(config);
            if (m_config.sourceOption == Audio::AudioExporterConfig::SO_All) {
                m_config.sources.clear();
                m_config.sources.reserve(model->tracks().size());
                for (int index = 0; index < model->tracks().size(); ++index)
                    m_config.sources.append(index);
            }
            const auto tracks = model->tracks();
            m_sourceTracks.reserve(m_config.sources.size());
            for (const auto source : m_config.sources)
                m_sourceTracks.append(tracks.at(source));
            m_exporter->configureAutomationBackend(model, std::move(projectPath));
            m_exporter->setConfigInternal(fromAutomationDto(m_config));
        }

        AudioExportPreviewDto preview() const override {
            return {
                .baseDirectory = QDir(m_exporter->projectDirectoryInternal())
                                     .absoluteFilePath(m_config.fileDirectory),
                .filePaths = m_exporter->dryRunInternal(),
                .warningFlags = static_cast<quint32>(m_exporter->warningInternal()),
            };
        }

        void prepare(std::function<void(double)> progress, PreparationFinished finished) override {
            m_progress = std::move(progress);
            m_finished = std::move(finished);
            m_deadline.setSingleShot(true);
            m_deadline.setInterval(std::chrono::minutes(5));
            connect(&m_deadline, &QTimer::timeout, this, [this] {
                m_timedOut = true;
                scheduleCheck();
            });
            m_deadline.start();
            scheduleCheck();
        }

        AudioExportBackendResult execute(const AudioExportObserver &observer,
                                         const bool deferPublish) override {
            if (m_cancellationRequested.load(std::memory_order_acquire))
                return {.state = AudioExportBackendState::Canceled};
            // A progress callback can commit an edit or replace the document. Resolve again
            // before opening streams, then render exclusively from the frozen graph.
            const auto inputs = inspectInputs();
            if (!inputs.failure.isEmpty())
                return {.state = AudioExportBackendState::Failed, .errorMessage = inputs.failure};
            if (inputs.pending > 0)
                return {.state = AudioExportBackendState::Failed,
                        .errorMessage = QStringLiteral("Audio export sources changed")};
            const auto release = qScopeGuard([context = m_audioContext] {
                if (context)
                    context->setExporting(false);
            });
            Audio::Graph::OfflineProject project;
            QString error;
            if (!project.load(*m_model, inputs.audible, inputs.pieceIds, m_config.sampleRate,
                              error))
                return {.state = AudioExportBackendState::Failed, .errorMessage = error};
            m_audioContext->setExporting(true);
            if (m_cancellationRequested.load(std::memory_order_acquire))
                return {.state = AudioExportBackendState::Canceled};
            const auto progressConnection = QObject::connect(
                m_exporter.get(), &Audio::AudioExporter::progressChanged,
                [callback = observer.progress](const double progress, const int sourceIndex) {
                    if (callback)
                        callback(progress, sourceIndex);
                });
            const auto clippingConnection =
                QObject::connect(m_exporter.get(), &Audio::AudioExporter::clippingDetected,
                                 [callback = observer.clipping](int index, const QString &name) {
                                     if (callback)
                                         callback(index, name);
                                 });
            const auto warningConnection = QObject::connect(
                m_exporter.get(), &Audio::AudioExporter::warningAdded,
                [callback = observer.warning](const QString &message, const int sourceIndex) {
                    if (callback)
                        callback(message, sourceIndex);
                });
            const auto result = m_exporter->execInternal(project, deferPublish);
            QObject::disconnect(progressConnection);
            QObject::disconnect(clippingConnection);
            QObject::disconnect(warningConnection);
            switch (result) {
                case Audio::AudioExporter::R_Ok:
                    return {.state = AudioExportBackendState::Succeeded};
                case Audio::AudioExporter::R_Abort:
                    return {.state = AudioExportBackendState::Canceled};
                case Audio::AudioExporter::R_Fail:
                    return {.state = AudioExportBackendState::Failed,
                            .errorMessage = m_exporter->errorString()};
            }
            return {.state = AudioExportBackendState::Failed,
                    .errorMessage = QStringLiteral("Unknown audio export result")};
        }

        AudioExportBackendResult publish(const AudioExportObserver &observer,
                                         const bool allowOverwrite) override {
            const auto warningConnection = QObject::connect(
                m_exporter.get(), &Audio::AudioExporter::warningAdded,
                [callback = observer.warning](const QString &message, const int sourceIndex) {
                    if (callback)
                        callback(message, sourceIndex);
                });
            const auto result = m_exporter->publishInternal(allowOverwrite);
            QObject::disconnect(warningConnection);
            if (result == Audio::AudioExporter::R_Ok)
                return {.state = AudioExportBackendState::Succeeded};
            return {.state = AudioExportBackendState::Failed,
                    .errorMessage = m_exporter->errorString().isEmpty()
                                        ? QStringLiteral("Audio export publication failed")
                                        : m_exporter->errorString()};
        }

        void cancel() override {
            m_cancellationRequested.store(true, std::memory_order_release);
            const auto interrupt = [this] {
                if (m_finished)
                    scheduleCheck();
                else
                    m_exporter->cancelInternal(false, {});
            };
            if (thread() == QThread::currentThread())
                interrupt();
            else
                QMetaObject::invokeMethod(this, interrupt, Qt::QueuedConnection);
        }

        void cleanup() override {
            m_exporter->cleanUpInternal();
        }

    private:
        struct Inputs {
            QList<Track *> audible;
            QSet<int> pieceIds;
            QList<QPointer<InferPiece>> waitingForAudio;
            QSet<int> loadingClips;
            QString failure;
            bool waitingForWords = false;
            int total = 0;
            int pending = 0;
        };

        [[nodiscard]] Inputs inspectInputs() const {
            Inputs inputs;
            if (!m_audioContext || !m_model) {
                inputs.failure = QStringLiteral("Audio context is unavailable");
                return inputs;
            }
            if (m_audioContext->isExporting()) {
                inputs.failure = QStringLiteral("Audio export is already running for this project");
                return inputs;
            }
            if (!resolveSourceTracks(inputs.audible)) {
                inputs.failure = QStringLiteral("Audio export sources changed");
                return inputs;
            }
            if (m_config.muteSoloEnabled) {
                const bool throughMaster =
                    m_config.mixingOption != Audio::AudioExporterConfig::MO_Separated;
                if (throughMaster && m_model->masterControl().mute()) {
                    inputs.audible.clear();
                    return inputs;
                }
                const auto &all = m_model->tracks();
                const bool solo = std::any_of(all.cbegin(), all.cend(), [](const Track *track) {
                    return track->control().solo();
                });
                inputs.audible.removeIf([solo](const Track *track) {
                    return track->control().mute() || (solo && !track->control().solo());
                });
            }
            const auto *decoder = AudioDecodingController::instance();
            const auto *inference = InferController::instance();
            for (auto *track : std::as_const(inputs.audible)) {
                for (auto *clip : track->clips()) {
                    if (clip->mute())
                        continue;
                    if (auto *audio = qobject_cast<AudioClip *>(clip)) {
                        ++inputs.total;
                        if (decoder && decoder->hasPendingLoad(audio->id())) {
                            inputs.loadingClips.insert(audio->id());
                            ++inputs.pending;
                        } else if (audio->pathStatus() != AudioClip::PathStatus::Normal) {
                            inputs.failure =
                                Audio::AudioExporter::tr("Cannot load audio for clip \"%1\". "
                                                         "Relink the file or mute the clip.")
                                    .arg(audio->name());
                            return inputs;
                        }
                        continue;
                    }
                    auto *voice = qobject_cast<SingingClip *>(clip);
                    if (!voice || voice->notes().count() == 0)
                        continue;
                    // During pronunciation and phoneme conversion the old pieces can still
                    // report success, or the first segmentation may not have happened yet.
                    if (inference && inference->hasPendingWordConversion(voice->id())) {
                        inputs.waitingForWords = true;
                        ++inputs.total;
                        ++inputs.pending;
                        continue;
                    }
                    const auto pieces = Audio::Graph::audiblePieces(*voice, m_model->timeline(),
                                                                    m_config.sampleRate);
                    if (!pieces) {
                        inputs.failure =
                            Audio::AudioExporter::tr(
                                "Check the singer and lyrics in clip \"%1\" or mute the clip.")
                                .arg(voice->name());
                        return inputs;
                    }
                    for (auto *piece : *pieces) {
                        ++inputs.total;
                        if (piece->acousticInferStatus == Failed) {
                            inputs.failure =
                                Audio::AudioExporter::tr("Inference failed for clip \"%1\".")
                                    .arg(voice->name());
                            return inputs;
                        }
                        if (piece->acousticInferStatus == Success) {
                            inputs.pieceIds.insert(piece->id());
                        } else {
                            inputs.waitingForAudio.append(piece);
                            ++inputs.pending;
                        }
                    }
                }
            }
            return inputs;
        }

        void scheduleCheck() {
            if (m_checkScheduled || !m_finished)
                return;
            m_checkScheduled = true;
            // A progress observer can pump events while canceling or editing the project.
            // Let the active check unwind before calling the observer again.
            if (m_checkRunning)
                return;
            QTimer::singleShot(0, this, [this] {
                const SingletonRegistry::Scope scope(m_context);
                m_checkScheduled = false;
                if (!m_finished)
                    return;
                const QPointer<AudioExportJobAdapter> self(this);
                m_checkRunning = true;
                checkPreparation();
                if (!self)
                    return;
                m_checkRunning = false;
                if (std::exchange(m_checkScheduled, false))
                    scheduleCheck();
            });
        }

        void checkPreparation() {
            if (m_cancellationRequested.load(std::memory_order_acquire))
                return finishPreparation({.state = AudioExportBackendState::Canceled});
            if (m_timedOut)
                return finishPreparation(
                    {.state = AudioExportBackendState::Failed,
                     .errorMessage = Audio::AudioExporter::tr(
                         "Audio export timed out waiting for the source clips.")});
            const auto inputs = inspectInputs();
            if (!inputs.failure.isEmpty())
                return finishPreparation(
                    {.state = AudioExportBackendState::Failed, .errorMessage = inputs.failure});
            if (inputs.pending == 0) {
                if (m_progress)
                    m_progress(1.0);
                return finishPreparation({.state = AudioExportBackendState::Succeeded});
            }

            // Rebuild subscriptions after topology changes. Check on the next event-loop
            // turn so a signal in the middle of a command cannot expose a partial edit.
            m_watch = std::make_unique<QObject>();
            auto *watch = m_watch.get();
            const auto changed = [this] { scheduleCheck(); };
            const auto advanced = [this] {
                m_deadline.start();
                scheduleCheck();
            };
            connect(m_model, &AppModel::modelChanged, watch, changed);
            connect(m_model, &AppModel::timelineChanged, watch, changed);
            connect(m_model, &AppModel::trackChanged, watch, changed);
            connect(m_model, &AppModel::trackMoved, watch, changed);
            connect(m_model, &AppModel::masterControlChanged, watch, changed);
            for (auto *track : m_model->tracks())
                connect(track, &Track::propertyChanged, watch, changed);
            for (auto *track : inputs.audible) {
                connect(track, &Track::clipChanged, watch, changed);
                for (auto *clip : track->clips()) {
                    connect(clip, &Clip::propertyChanged, watch, changed);
                    if (auto *voice = qobject_cast<SingingClip *>(clip)) {
                        connect(voice, &SingingClip::piecesChanged, watch, advanced);
                        connect(voice, &SingingClip::noteChanged, watch, changed);
                    }
                }
            }
            if (!inputs.loadingClips.isEmpty()) {
                connect(AudioDecodingController::instance(),
                        &AudioDecodingController::loadActivityChanged, watch,
                        [loading = inputs.loadingClips, advanced](int clipId) {
                            if (loading.contains(clipId))
                                advanced();
                        });
            }
            auto *inference = InferController::instance();
            if (inputs.waitingForWords)
                connect(inference, &InferController::wordConversionChanged, watch, changed);
            for (const auto &piece : inputs.waitingForAudio) {
                if (!piece)
                    return scheduleCheck();
                connect(piece.data(), &InferPiece::statusChanged, watch, advanced);
                connect(piece.data(), &InferPiece::stateChanged, watch, advanced);
                // A progress update on one piece should not scan the entire controller's
                // pipeline list again for every other pending piece.
                auto &producer = m_producers[piece->id()];
                if (!producer || producer->stopped() || &producer->piece() != piece.data())
                    producer = inference ? inference->currentPipeline(*piece) : nullptr;
                if (!producer && inference && !m_recovered.contains(piece->id())) {
                    // Canceling a user inference request can leave a pending piece with no
                    // producer. Recover at most once for this export, without replacing work.
                    m_recovered.insert(piece->id());
                    inference->ensurePieceInference(*piece);
                    if (!piece)
                        return scheduleCheck();
                    producer = inference->currentPipeline(*piece);
                }
                if (!producer)
                    return finishPreparation(
                        {.state = AudioExportBackendState::Failed,
                         .errorMessage =
                             Audio::AudioExporter::tr("Inference could not start for clip \"%1\".")
                                 .arg(piece->clip->name())});
                connect(producer.data(), &QObject::destroyed, watch, changed);
                if (piece->acousticInferStatus == Pending) {
                    m_requested.insert(piece->id());
                    producer->notifyPlaybackStarted();
                }
            }
            if (m_progress)
                m_progress(1.0 - static_cast<double>(inputs.pending) / inputs.total);
        }

        void finishPreparation(AudioExportBackendResult result) {
            m_deadline.stop();
            m_watch.reset();
            m_producers.clear();
            auto finished = std::exchange(m_finished, {});
            m_progress = {};
            if (m_cancellationRequested.load(std::memory_order_acquire))
                result.state = AudioExportBackendState::Canceled;
            if (result.state != AudioExportBackendState::Succeeded && !m_requested.isEmpty() &&
                playbackController &&
                playbackController->playbackStatus() != PlaybackGlobal::Playing) {
                if (auto *inference = InferController::instance())
                    inference->suspendPendingAcousticInference(m_requested);
            }
            // The callback can release the final owner of this adapter.
            finished(std::move(result));
        }

        [[nodiscard]] bool resolveSourceTracks(QList<Track *> &result) const {
            result.clear();
            if (!m_model)
                return false;
            const auto tracks = m_model->tracks();
            if (m_config.sourceOption == Audio::AudioExporterConfig::SO_All &&
                tracks.size() != m_sourceTracks.size()) {
                return false;
            }
            for (int i = 0; i < m_config.sources.size(); ++i) {
                const auto source = m_config.sources.at(i);
                const auto track = m_sourceTracks.at(i);
                if (!track || source < 0 || source >= tracks.size() ||
                    tracks.at(source) != track.data()) {
                    return false;
                }
                result.append(track.data());
            }
            return true;
        }

        QPointer<AppModel> m_model;
        QPointer<AudioContext> m_audioContext;
        std::unique_ptr<Audio::AudioExporter> m_exporter;
        AudioExportConfigDto m_config;
        QList<QPointer<Track>> m_sourceTracks;
        std::atomic_bool m_cancellationRequested = false;
        const SingletonRegistry::Context m_context = SingletonRegistry::current();
        std::function<void(double)> m_progress;
        PreparationFinished m_finished;
        std::unique_ptr<QObject> m_watch;
        QHash<int, QPointer<InferPipeline>> m_producers;
        QSet<int> m_requested;
        QSet<int> m_recovered;
        QTimer m_deadline;
        bool m_checkScheduled = false;
        bool m_checkRunning = false;
        bool m_timedOut = false;
    };

    AudioExportRuntimeServices createAudioExportAutomationServices() {
        AudioExportRuntimeServices services;
        services.createJob = [](AppModel *model, const QString &projectPath,
                                const AudioExportConfigDto &config)
            -> AutomationResult<std::shared_ptr<IAudioExportJob>> {
            if (!model) {
                AutomationError error;
                error.code = AutomationErrorCode::ModuleNotReady;
                error.message = QStringLiteral("AppModel is unavailable");
                return error;
            }
            for (const auto source : config.sources) {
                if (source < 0 || source >= model->tracks().size()) {
                    return AutomationError::invalidArgument(
                        QStringLiteral("config.sources"),
                        QStringLiteral("Audio export source index is out of range"));
                }
            }
            if (config.fileType == 3 &&
                !Audio::AudioExporterConfig::mp3BitratesForSampleRate(config.sampleRate)
                     .contains(config.formatBitrate)) {
                // The sample rate selects the MPEG version, and the encoder maps the
                // bitrate onto a compression level without snapping it, so a bitrate
                // outside that family would only fail once encoding starts.
                return AutomationError::invalidArgument(
                    QStringLiteral("config.format_bitrate"),
                    QStringLiteral("Audio export MP3 bitrate is unavailable for the sample rate"));
            }
            return std::shared_ptr<IAudioExportJob>(
                std::make_shared<AudioExportJobAdapter>(model, projectPath, config));
        };
        services.schedule = [](std::function<void()> execute) {
            if (auto *runtime = AppContext::instance<CoreRuntime>()) {
                QTimer::singleShot(0, runtime,
                                   [context = SingletonRegistry::current(),
                                    execute = std::move(execute)]() mutable {
                                       const SingletonRegistry::Scope scope(context);
                                       execute();
                                   });
                return;
            }
            execute();
        };
        return services;
    }

} // namespace Automation
