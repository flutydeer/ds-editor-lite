#include "AudioExporter.h"

#include "AppContext.h"
#include "Automation/AudioExportAutomationAdapter.h"
#include "Automation/CoreRuntime.h"
#include "AudioContext.h"
#include "AudioFilePublisher.h"
#include "AudioExporter_p.h"
#include "Controller/AppController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QVariant>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QHash>
#include <QTemporaryFile>

#include <algorithm>
#include <cstdlib>

#include <TalcsCore/TransportAudioSource.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsFormat/AudioFormatIO.h>
#include <TalcsDspx/DspxProjectAudioExporter.h>
#include <TalcsDspx/DspxProjectContext.h>
#include <TalcsDspx/DspxTrackContext.h>

#include <Modules/Audio/AudioSettings.h>

namespace Audio {
    using namespace Internal;

    AudioExporterConfig::AudioExporterConfig() : d(new AudioExporterConfigData) {
    }

    AudioExporterConfig::AudioExporterConfig(const AudioExporterConfig &) noexcept = default;

    AudioExporterConfig &
        AudioExporterConfig::operator=(const AudioExporterConfig &) noexcept = default;

    AudioExporterConfig::~AudioExporterConfig() = default;

    QString AudioExporterConfig::fileName() const {
        return d->fileName;
    }

    void AudioExporterConfig::setFileName(const QString &a_) {
        d->fileName = a_;
    }

    QString AudioExporterConfig::fileDirectory() const {
        return d->fileDirectory;
    }

    void AudioExporterConfig::setFileDirectory(const QString &a_) {
        d->fileDirectory = a_;
    }

    AudioExporterConfig::FileType AudioExporterConfig::fileType() const {
        return d->fileType;
    }

    void AudioExporterConfig::setFileType(const AudioExporterConfig::FileType a_) {
        d->fileType = a_;
    }

    bool AudioExporterConfig::formatMono() const {
        return d->formatMono;
    }

    void AudioExporterConfig::setFormatMono(const bool a_) {
        d->formatMono = a_;
    }

    QStringList AudioExporterConfig::formatOptionsOfType(const FileType type) {
        switch (type) {
            case FT_Wav:
                return {
                    QApplication::translate("Audio::AudioExporterConfig",
                                            "32-bit float (IEEE 754)"),
                    QApplication::translate("Audio::AudioExporterConfig", "24-bit PCM"),
                    QApplication::translate("Audio::AudioExporterConfig", "16-bit PCM"),
                    QApplication::translate("Audio::AudioExporterConfig", "Unsigned 8-bit PCM"),
                };
            case FT_Flac:
                return {
                    QApplication::translate("Audio::AudioExporterConfig", "24-bit PCM"),
                    QApplication::translate("Audio::AudioExporterConfig", "16-bit PCM"),
                    QApplication::translate("Audio::AudioExporterConfig", "8-bit PCM"),
                };
            default:
                return {};
        }
    }

    QString AudioExporterConfig::extensionOfType(const FileType type) {
        switch (type) {
            case FT_Wav:
                return QStringLiteral("wav");
            case FT_Flac:
                return QStringLiteral("flac");
            case FT_OggVorbis:
                return QStringLiteral("ogg");
            case FT_Mp3:
                return QStringLiteral("mp3");
        }
        return {};
    }

    int AudioExporterConfig::formatOption() const {
        return d->formatOption;
    }

    void AudioExporterConfig::setFormatOption(const int a_) {
        d->formatOption = a_;
    }

    int AudioExporterConfig::formatQuality() const {
        return d->formatQuality;
    }

    void AudioExporterConfig::setFormatQuality(const int a_) {
        d->formatQuality = a_;
    }

    int AudioExporterConfig::formatCompression() const {
        return d->formatCompression;
    }

    void AudioExporterConfig::setFormatCompression(const int a_) {
        d->formatCompression = a_;
    }

    int AudioExporterConfig::formatBitrate() const {
        return d->formatBitrate;
    }

    void AudioExporterConfig::setFormatBitrate(const int a_) {
        d->formatBitrate = a_;
    }

    namespace {
        // MPEG Layer III bitrate families, mirroring libsndfile's MPEG version
        // selection (mpeg_l3_encode.c: the encoder picks MPEG-1 at >= 32 kHz,
        // MPEG-2 at >= 16 kHz and MPEG-2.5 below). The maximum and minimum
        // bound the bitrate that the compression level may select, and the
        // listed values are the ones offered to the user.
        struct Mp3BitrateFamily {
            double minimumSampleRate;
            int maximumBitrate;
            int minimumBitrate;
            QList<int> bitrates;
        };

        const QList<Mp3BitrateFamily> &mp3BitrateFamilies() {
            static const QList<Mp3BitrateFamily> families{
                {32000.0, 320, 32, {96, 128, 160, 192, 256, 320}},
                {16000.0, 160, 8,  {64, 96, 128, 160}          },
                {0.0,     64,  8,  {32, 48, 64}                },
            };
            return families;
        }

        const Mp3BitrateFamily &mp3BitrateFamily(double sampleRate) {
            for (const auto &family : mp3BitrateFamilies()) {
                if (sampleRate >= family.minimumSampleRate)
                    return family;
            }
            return mp3BitrateFamilies().last();
        }
    }

    QList<int> AudioExporterConfig::mp3BitratesForSampleRate(const double sampleRate) {
        return mp3BitrateFamily(sampleRate).bitrates;
    }

    int AudioExporterConfig::mp3BitrateForSampleRate(const int bitrate, const double sampleRate) {
        const auto &bitrates = mp3BitrateFamily(sampleRate).bitrates;
        if (bitrates.isEmpty())
            return bitrate;
        int nearest = bitrates.first();
        for (const auto candidate : bitrates) {
            if (std::abs(candidate - bitrate) < std::abs(nearest - bitrate))
                nearest = candidate;
        }
        return nearest;
    }

    double AudioExporterConfig::mp3CompressionLevel(const int bitrate,
                                                    const double sampleRate) {
        const auto &family = mp3BitrateFamily(sampleRate);
        const auto span = double(family.maximumBitrate - family.minimumBitrate);
        if (span <= 0.0)
            return 0.0;
        // libsndfile turns the level back into an int-truncated bitrate:
        //   bitrate = int(maximum - level * span)
        // Aim at the middle of the interval that truncates to the requested
        // bitrate so rounding never lands on a neighbouring table entry, which
        // LAME would reject.
        const auto target = std::clamp(double(bitrate) + 0.5, double(family.minimumBitrate),
                                       double(family.maximumBitrate));
        return std::clamp((double(family.maximumBitrate) - target) / span, 0.0, 1.0);
    }

    double AudioExporterConfig::formatSampleRate() const {
        return d->formatSampleRate;
    }

    void AudioExporterConfig::setFormatSampleRate(const double a_) {
        d->formatSampleRate = a_;
    }

    AudioExporterConfig::MixingOption AudioExporterConfig::mixingOption() const {
        return d->mixingOption;
    }

    void AudioExporterConfig::setMixingOption(const AudioExporterConfig::MixingOption a_) {
        d->mixingOption = a_;
    }

    bool AudioExporterConfig::isMuteSoloEnabled() const {
        return d->isMuteSoloEnabled;
    }

    void AudioExporterConfig::setMuteSoloEnabled(const bool a_) {
        d->isMuteSoloEnabled = a_;
    }

    AudioExporterConfig::SourceOption AudioExporterConfig::sourceOption() const {
        return d->sourceOption;
    }

    void AudioExporterConfig::setSourceOption(const AudioExporterConfig::SourceOption a_) {
        d->sourceOption = a_;
    }

    QList<int> AudioExporterConfig::source() const {
        return d->source;
    }

    void AudioExporterConfig::setSource(const QList<int> &a_) {
        d->source = a_;
    }

    AudioExporterConfig::TimeRange AudioExporterConfig::timeRange() const {
        return d->timeRange;
    }

    void AudioExporterConfig::setTimeRange(const AudioExporterConfig::TimeRange a_) {
        d->timeRange = a_;
    }

    QVariantMap AudioExporterConfig::toVariantMap() const {
        return QVariantMap({
            {"fileName",          d->fileName                   },
            {"fileDirectory",     d->fileDirectory              },
            {"fileType",          d->fileType                   },
            {"formatMono",        d->formatMono                 },
            {"formatOption",      d->formatOption               },
            {"formatQuality",     d->formatQuality              },
            {"formatCompression", d->formatCompression          },
            {"formatBitrate",     d->formatBitrate              },
            {"formatSampleRate",  d->formatSampleRate           },
            {"mixingOption",      d->mixingOption               },
            {"isMuteSoloEnabled", d->isMuteSoloEnabled          },
            {"sourceOption",      d->sourceOption               },
            {"source",            QVariant::fromValue(d->source)},
            {"timeRange",         d->timeRange                  },
        });
    }

    AudioExporterConfig AudioExporterConfig::fromVariantMap(const QVariantMap &map) {
        AudioExporterConfig config;
        config.d->fileName = map.value("fileName").toString();
        config.d->fileDirectory = map.value("fileDirectory").toString();
        config.d->fileType = static_cast<FileType>(map.value("fileType").toInt());
        config.d->formatMono = map.value("formatMono").toBool();
        config.d->formatOption = map.value("formatOption").toInt();
        config.d->formatQuality = map.value("formatQuality", config.d->formatQuality).toInt();
        // Configurations written before the encoder parameters were split keep
        // their per-format defaults instead of reading as zero.
        config.d->formatCompression =
            map.value("formatCompression", config.d->formatCompression).toInt();
        config.d->formatBitrate = map.value("formatBitrate", config.d->formatBitrate).toInt();
        config.d->formatSampleRate = map.value("formatSampleRate").toDouble();
        config.d->mixingOption = static_cast<MixingOption>(map.value("mixingOption").toInt());
        config.d->isMuteSoloEnabled = map.value("isMuteSoloEnabled").toBool();
        config.d->sourceOption = static_cast<SourceOption>(map.value("sourceOption").toInt());
        config.d->source = map.value("source").value<QList<int>>();
        config.d->timeRange = static_cast<TimeRange>(map.value("timeRange").toInt());
        return config;
    }

    bool AudioExporterConfig::operator==(const AudioExporterConfig &other) const {
        return d->fileName == other.d->fileName && d->fileDirectory == other.d->fileDirectory &&
               d->fileType == other.d->fileType && d->formatMono == other.d->formatMono &&
               d->formatOption == other.d->formatOption &&
               d->formatQuality == other.d->formatQuality &&
               d->formatCompression == other.d->formatCompression &&
               d->formatBitrate == other.d->formatBitrate &&
               d->formatSampleRate == other.d->formatSampleRate &&
               d->mixingOption == other.d->mixingOption &&
               d->isMuteSoloEnabled == other.d->isMuteSoloEnabled &&
               d->sourceOption == other.d->sourceOption && d->source == other.d->source &&
               d->timeRange == other.d->timeRange;
    }

    QString AudioExporterPrivate::projectName() const {
        const auto path =
            automationBackend ? projectPath : documentWorkflowController->projectPath();
        const auto name = QFileInfo(path).completeBaseName();
        return name.isEmpty()
                   ? QCoreApplication::translate("Audio::AudioExporterPrivate", "Untitled")
                   : name;
    }

    auto AudioExporterPrivate::projectDirectory() const -> QString {
        const auto path =
            automationBackend ? projectPath : documentWorkflowController->projectPath();
        if (const auto dir = QFileInfo(path).dir(); dir.isRelative()) {
            const auto documents =
                QStandardPaths::standardLocations(QStandardPaths::DocumentsLocation);
            return documents.isEmpty() ? QDir::homePath() : documents.first();
        } else {
            return dir.path();
        }
    }

    QString AudioExporterPrivate::trackName(const int trackIndex) const {
        const auto currentModel = model ? model : appModel;
        return currentModel->tracks().at(trackIndex)->name();
    }

    talcs::DspxProjectContext *AudioExporterPrivate::projectContext() const {
        return context ? context : AudioContext::instance();
    }

    QPair<int, int> AudioExporterPrivate::calculateRange() const {
        const auto currentModel = model ? model : appModel;
        return {0, currentModel->projectLengthInTicks()}; // TODO
    }

    QList<int> AudioExporterPrivate::selectedSources() const {
        return {}; // TODO
    }

    bool AudioExporterPrivate::calculateTemplate(QString &templateString) const {
        return calculateTemplate(templateString, {}, -1);
    }

    bool AudioExporterPrivate::calculateTemplate(QString &templateString, const QString &trackName,
                                                 const int trackIndex) const {
        static const QRegularExpression re(R"re(\$\{(.*?)\})re");
        bool allTemplatesMatch = true;
        const QStringView templateStringView(templateString);
        qsizetype pos = 0;
        QString result;
        auto matchIt =
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
            re.globalMatchView(templateStringView);
#else
            re.globalMatch(templateStringView);
#endif
        for (; matchIt.hasNext(); matchIt.next()) {
            const auto match = matchIt.peekNext();
            const auto templateName = match.capturedView(1);
            auto replacedText = match.captured(0);
            if (templateName == "projectName") {
                replacedText = projectName();
            } else if (templateName == "sampleRate") {
                // File-name template substitutions are stable machine-readable text.
                replacedText = QString::number(config.formatSampleRate()).replace('.', '_');
            } else if (templateName == "today") {
                replacedText = QDate::currentDate().toString("yyyyMMdd");
            } else if (templateName == "$") {
                replacedText = QStringLiteral("$");
            } else if (trackIndex != -1) {
                if (templateName == "trackName") {
                    replacedText = trackName;
                } else if (templateName == "trackIndex") {
                    // File-name template substitutions are stable machine-readable text.
                    replacedText = QString::number(trackIndex + 1);
                } else {
                    allTemplatesMatch = false;
                }
            } else {
                allTemplatesMatch = false;
            }
            result += templateStringView.sliced(pos, match.capturedStart(0) - pos);
            result += replacedText;
            pos = match.capturedEnd(0);
        }
        result += templateStringView.last(templateStringView.length() - pos);
        templateString = result;
        return allTemplatesMatch;
    }

    int AudioExporterPrivate::calculateFormat() const {
        int format = 0;
        switch (config.fileType()) {
            case AudioExporterConfig::FT_Wav:
                format |= talcs::AudioFormatIO::WAV;
                switch (config.formatOption()) {
                    case 0:
                        format |= talcs::AudioFormatIO::FLOAT;
                        return format;
                    case 1:
                        format |= talcs::AudioFormatIO::PCM_24;
                        return format;
                    case 2:
                        format |= talcs::AudioFormatIO::PCM_16;
                        return format;
                    case 3:
                        format |= talcs::AudioFormatIO::PCM_U8;
                        return format;
                }
                break;
            case AudioExporterConfig::FT_Flac:
                format |= talcs::AudioFormatIO::FLAC;
                switch (config.formatOption()) {
                    case 0:
                        format |= talcs::AudioFormatIO::PCM_24;
                        return format;
                    case 1:
                        format |= talcs::AudioFormatIO::PCM_16;
                        return format;
                    case 2:
                        format |= talcs::AudioFormatIO::PCM_S8;
                        return format;
                }
                break;
            case AudioExporterConfig::FT_OggVorbis:
                format |= static_cast<int>(talcs::AudioFormatIO::OGG) |
                          static_cast<int>(talcs::AudioFormatIO::VORBIS);
                return format;
            case AudioExporterConfig::FT_Mp3:
                format |= static_cast<int>(talcs::AudioFormatIO::MPEG) |
                          static_cast<int>(talcs::AudioFormatIO::MPEG_LAYER_III);
                return format;
        }
        return 0;
    }

    void AudioExporterPrivate::updateFileListAndWarnings() {
        warning = {};
        if (config.fileType() == AudioExporterConfig::FT_Mp3 ||
            config.fileType() == AudioExporterConfig::FT_OggVorbis)
            warning |= AudioExporter::W_LossyFormat;
        fileList.clear();
        if (config.source().isEmpty()) {
            warning |= AudioExporter::W_NoFile;
        } else if (config.mixingOption() == AudioExporterConfig::MO_Mixed) {
            auto calculatedFileName = config.fileName();
            if (!calculateTemplate(calculatedFileName))
                warning |= AudioExporter::W_UnrecognizedTemplate;
            const auto fileInfo =
                QFileInfo(QDir(QDir(projectDirectory()).absoluteFilePath(config.fileDirectory()))
                              .absoluteFilePath(calculatedFileName));
            fileList.append(fileInfo.absoluteFilePath());
        } else {
            for (const auto index : config.source()) {
                auto calculatedFileName = config.fileName();
                if (!calculateTemplate(calculatedFileName, trackName(index), index))
                    warning |= AudioExporter::W_UnrecognizedTemplate;
                auto fileInfo = QFileInfo(
                    QDir(QDir(projectDirectory()).absoluteFilePath(config.fileDirectory()))
                        .absoluteFilePath(calculatedFileName));
                fileList.append(fileInfo.absoluteFilePath());
            }
        }
        outputPlan = planAudioFiles(fileList);
        if (!outputPlan.existing.isEmpty())
            warning |= AudioExporter::W_WillOverwrite;
        if (!outputPlan.duplicates.isEmpty())
            warning |= AudioExporter::W_DuplicatedFile;
    }

    AudioExporter::AudioExporter(Core::IProjectWindow *window, QObject *parent)
        : QObject(parent), d_ptr(new AudioExporterPrivate) {
        Q_D(AudioExporter);
        d->q_ptr = this;
        d->windowHandle = window;
    }

    AudioExporter::~AudioExporter() = default;

    Core::IProjectWindow *AudioExporter::windowHandle() const {
        Q_D(const AudioExporter);
        return d->windowHandle;
    }

    QStringList AudioExporter::presets() {
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime)
            return {};
        const auto snapshot = runtime->settings().getSettings();
        if (!snapshot)
            return {};
        QStringList result;
        for (const auto &preset : snapshot.get().audio.audioExporterPresets)
            result.append(preset.name);
        return result;
    }

    QList<QPair<QString, AudioExporterConfig>> AudioExporter::predefinedPresets() {
        // Built from the configuration defaults so the encoder parameters have a
        // single source of truth.
        const auto makePreset = [](const AudioExporterConfig::FileType fileType,
                                   const bool separated) {
            AudioExporterConfig config;
            config.setFileName(
                QStringLiteral("${projectName}%1.%2")
                    .arg(separated ? QStringLiteral("_${trackIndex}_${trackName}") : QString(),
                         AudioExporterConfig::extensionOfType(fileType)));
            config.setFileType(fileType);
            config.setFormatMono(false);
            config.setFormatOption(0);
            config.setFormatSampleRate(44100);
            config.setMixingOption(separated ? AudioExporterConfig::MO_SeparatedThruMaster
                                             : AudioExporterConfig::MO_Mixed);
            config.setMuteSoloEnabled(true);
            config.setSourceOption(AudioExporterConfig::SO_All);
            config.setTimeRange(AudioExporterConfig::TR_All);
            return config;
        };
        return {
            {tr("WAV - Mixed"),
             makePreset(AudioExporterConfig::FT_Wav, false)                  },
            {tr("WAV - Separated"),
             makePreset(AudioExporterConfig::FT_Wav, true)                   },
            {tr("FLAC - Mixed"),
             makePreset(AudioExporterConfig::FT_Flac, false)                 },
            {tr("FLAC - Separated"),
             makePreset(AudioExporterConfig::FT_Flac, true)                  },
            {tr("Ogg/Vorbis - Mixed"),
             makePreset(AudioExporterConfig::FT_OggVorbis, false)            },
            {tr("Ogg/Vorbis - Separated"),
             makePreset(AudioExporterConfig::FT_OggVorbis, true)             },
        };
    }

    AudioExporterConfig AudioExporter::preset(const QString &name) {
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime)
            return {};
        const auto snapshot = runtime->settings().getSettings();
        if (!snapshot)
            return {};
        for (const auto &preset : snapshot.get().audio.audioExporterPresets) {
            if (preset.name == name)
                return Automation::fromAutomationDto(preset.config);
        }
        return {};
    }

    void AudioExporter::addPreset(const QString &name, const AudioExporterConfig &config) {
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime)
            return;
        const auto snapshot = runtime->settings().getSettings();
        if (!snapshot)
            return;
        auto settings = snapshot.get().audio;
        bool replaced = false;
        for (auto &preset : settings.audioExporterPresets) {
            if (preset.name == name) {
                preset.config = Automation::toAutomationDto(config);
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            settings.audioExporterPresets.append({
                .name = name,
                .config = Automation::toAutomationDto(config),
            });
        }
        runtime->settings().updateAudio({}, settings);
    }

    bool AudioExporter::removePreset(const QString &name) {
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime)
            return false;
        const auto snapshot = runtime->settings().getSettings();
        if (!snapshot)
            return false;
        auto settings = snapshot.get().audio;
        const auto previousSize = settings.audioExporterPresets.size();
        settings.audioExporterPresets.removeIf(
            [&name](const Automation::AudioExportPresetDto &preset) {
                return preset.name == name;
            });
        if (settings.audioExporterPresets.size() == previousSize)
            return false;
        const auto result = runtime->settings().updateAudio({}, settings);
        return static_cast<bool>(result);
    }

    void AudioExporter::setConfig(const AudioExporterConfig &config) {
        Q_D(AudioExporter);
        d->config = config;
        d->warning = {};
        d->fileList.clear();
        d->outputPlan = {};
        d->previewVersion = {};
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime)
            return;
        d->previewVersion = runtime->documentVersion();
        const auto preview = runtime->audioExports().preview(d->previewVersion.documentId,
                                                             Automation::toAutomationDto(config));
        if (!preview)
            return;
        d->warning = static_cast<Warning>(preview.get().warningFlags);
        d->fileList = preview.get().filePaths;
    }

    void AudioExporter::configureAutomationBackend(AppModel *model, QString projectPath,
                                                   talcs::DspxProjectContext *projectContext) {
        Q_D(AudioExporter);
        d->model = model;
        d->projectPath = std::move(projectPath);
        d->context = projectContext;
        d->automationBackend = true;
    }

    void AudioExporter::setConfigInternal(const AudioExporterConfig &config) {
        Q_D(AudioExporter);
        d->config = config;
        d->updateFileListAndWarnings();
    }

    AudioExporterConfig AudioExporter::config() const {
        Q_D(const AudioExporter);
        return d->config;
    }

    AudioExporter::Warning AudioExporter::warning() const {
        Q_D(const AudioExporter);
        return d->warning;
    }

    AudioExporter::Warning AudioExporter::warningInternal() const {
        return warning();
    }

    QStringList AudioExporter::warningText(const AudioExporter::Warning warning) {
        QStringList list;
        if (warning & W_NoFile) {
            list.append(tr("No file will be exported. Please check if any source is selected."));
        }
        if (warning & W_DuplicatedFile) {
            list.append(tr("The files to be exported contain files with duplicate names. Please "
                           "check if the file name template is unique for each source."));
        }
        if (warning & W_WillOverwrite) {
            list.append(tr("The files to be exported contain files with the same name as existing "
                           "files. If continue, the existing files will be overwritten."));
        }
        if (warning & W_UnrecognizedTemplate) {
            list.append(tr("Unrecognized file name template. Please check the syntax of the file "
                           "name template."));
        }
        if (warning & W_LossyFormat) {
            list.append(tr("The currently selected file type is a lossy format. To avoid loss of "
                           "sound quality, please use WAV or FLAC format."));
        }
        return list;
    }

    QStringList AudioExporter::dryRun() const {
        Q_D(const AudioExporter);
        return d->fileList;
    }

    QStringList AudioExporter::dryRunInternal() const {
        return dryRun();
    }

    QString AudioExporter::projectDirectoryInternal() const {
        Q_D(const AudioExporter);
        return d->projectDirectory();
    }

    AudioExporter::Result AudioExporter::exec() {
        QEventLoop loop;
        std::optional<Result> result;
        start([&](Result value) {
            result = value;
            loop.quit();
        });
        if (!result)
            loop.exec();
        return *result;
    }

    AudioFilePlan AudioExporter::prepareExport() {
        Q_D(AudioExporter);
        setConfig(config());
        d->outputPlan = planAudioFiles(d->fileList);
        d->warning.setFlag(W_WillOverwrite, !d->outputPlan.existing.isEmpty());
        d->warning.setFlag(W_DuplicatedFile, !d->outputPlan.duplicates.isEmpty());
        return d->outputPlan;
    }

    void AudioExporter::start(std::function<void(Result)> finished) {
        startWithPlan(std::move(finished), nullptr);
    }

    void AudioExporter::startWithPlan(std::function<void(Result)> finished,
                                      const AudioFilePlan *confirmed) {
        Q_D(AudioExporter);
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime) {
            setErrorString(tr("Audio export runtime is unavailable"));
            finished(R_Fail);
            return;
        }

        if (confirmed && (!confirmed->valid() || *confirmed != d->outputPlan)) {
            setErrorString(tr("Audio export targets changed. Please check the export settings."));
            finished(R_Fail);
            return;
        }
        Automation::AudioExportObserver observer;
        const QPointer<AudioExporter> self(this);
        observer.progress = [self](const double progress, const int sourceIndex) {
            if (self)
                emit self->progressChanged(progress, sourceIndex);
        };
        observer.inferenceProgress = [self](const double progress) {
            if (self)
                emit self->inferenceProgressChanged(progress);
        };
        observer.clipping = [self](int trackIndex, const QString &trackName) {
            if (self)
                emit self->clippingDetected(trackIndex, trackName);
        };
        observer.warning = [self](const QString &message, const int sourceIndex) {
            if (self)
                emit self->warningAdded(message, sourceIndex);
        };
        const Automation::AudioExportPolicyDto policy{
            .allowOverwrite = confirmed && !confirmed->existing.isEmpty(),
            .allowUnrecognizedTemplate = true,
            .allowLossyFormat = true,
        };
        const auto recheck =
            [plan = d->outputPlan]() -> Automation::AutomationResult<Automation::AutomationUnit> {
            if (plan.valid() && planAudioFiles(plan.paths) != plan)
                return Automation::AutomationError::invalidArgument(
                    QStringLiteral("config.file_name"),
                    tr("Audio export targets changed. Please check the export settings."));
            return Automation::AutomationUnit{};
        };
        const auto authorize = [paths = d->fileList,
                                recheck](const Automation::AudioExportPreviewDto &preview)
            -> Automation::AutomationResult<Automation::AutomationUnit> {
            if (preview.filePaths != paths)
                return Automation::AutomationError::invalidArgument(
                    QStringLiteral("config.file_name"),
                    tr("Audio export targets changed. Please check the export settings."));
            return recheck();
        };
        const auto accepted = runtime->audioExports().start(
            {.expected = d->previewVersion, .source = Automation::InvocationSource::TrustedGui},
            Automation::toAutomationDto(config()), policy, std::move(observer), authorize, recheck);
        if (!accepted) {
            setErrorString(accepted.getError().message);
            finished(R_Fail);
            return;
        }
        d->lastTaskId = accepted.get().taskId;

        d->exportDocument = accepted.get().document.documentId;
        runtime->automationTasks().setTerminalCallback(
            d->lastTaskId,
            [self, finished = std::move(finished), context = SingletonRegistry::current()](
                const Automation::AutomationTaskSnapshot &task) {
                if (!self)
                    return;
                const SingletonRegistry::Scope scope(context);
                if (task.error)
                    self->setErrorString(task.error->message);
                finished(task.state == Automation::AutomationTaskState::Succeeded  ? R_Ok
                         : task.state == Automation::AutomationTaskState::Canceled ? R_Abort
                                                                                   : R_Fail);
            });
    }

    AudioExporter::Result AudioExporter::execInternal(const bool deferPublish) {
        Q_D(AudioExporter);

        const auto config = this->config();
        const auto projectContext = d->projectContext();
        clearErrorString();
        if (!d->outputPlan.valid() || planAudioFiles(d->fileList) != d->outputPlan) {
            setErrorString(tr("Audio export targets changed. Please check the export settings."));
            return R_Fail;
        }
        cleanUpInternal();

        {
            // prepare AudioFormatIO for exporting
            QObject o;
            std::unique_ptr<talcs::AudioFormatIO[]> ioList(
                new talcs::AudioFormatIO[d->fileList.size()]);
            for (int i = 0; i < d->fileList.size(); i++) {
                const auto &filename = d->fileList.at(i);
                const auto target = d->outputPlan.targets.value(filename);
                const auto file =
                    new QTemporaryFile(QFileInfo(target.resolvedPath)
                                           .dir()
                                           .filePath(QStringLiteral(".ds$XXXXXX.exporting")),
                                       &o);
                if (!file->open()) {
                    setErrorString(tr("Cannot open file for writing: %1").arg(filename));
                    return R_Fail;
                }
                const auto temporary = AudioFileTarget::inspect(file->fileName());
                if (!temporary.exists()) {
                    setErrorString(tr("Cannot open file for writing: %1").arg(filename));
                    return R_Fail;
                }
                d->pendingTemporaryFiles.insert(filename, temporary);
                file->setAutoRemove(false);
                auto &io = ioList[i];
                io.setStream(file);
                io.setSampleRate(config.formatSampleRate());
                io.setChannelCount(config.formatMono() ? 1 : 2);
                io.setFormat(d->calculateFormat());
                if (!io.open(talcs::AbstractAudioFormatIO::Write)) {
                    setErrorString(tr("Format not supported: %1").arg(io.errorString()));
                    return R_Fail;
                }
                // Each format reads its own encoder parameter. The level must be
                // applied after opening and before the first write, because
                // libsndfile initializes the encoder lazily from the level.
                double compressionLevel = 0.0;
                switch (config.fileType()) {
                    case AudioExporterConfig::FT_Flac:
                        compressionLevel = config.formatCompression() / 8.0;
                        break;
                    case AudioExporterConfig::FT_OggVorbis:
                        compressionLevel = 1.0 - config.formatQuality() / 100.0;
                        break;
                    case AudioExporterConfig::FT_Mp3:
                        compressionLevel = AudioExporterConfig::mp3CompressionLevel(
                            config.formatBitrate(), config.formatSampleRate());
                        break;
                    case AudioExporterConfig::FT_Wav:
                        break;
                }
                io.setCompressionLevel(compressionLevel);
            }

            // create and configure talcs::DspxProjectAudioExporter
            talcs::DspxProjectAudioExporter exporter(projectContext);
            auto cleanup = [=](void *) { d->currentExporter = nullptr; };
            std::unique_ptr<void, decltype(cleanup)> _1(this, cleanup);
            d->currentExporter = &exporter;
            exporter.setMonoChannel(config.formatMono());
            exporter.setThruMaster(config.mixingOption() ==
                                   AudioExporterConfig::MO_SeparatedThruMaster);
            exporter.setClippingCheckEnabled(AudioSettings::audioExporterClippingCheckEnabled());
            exporter.setMuteSoloEnabled(config.isMuteSoloEnabled());
            const auto [fst, snd] = d->calculateRange();
            exporter.setRange(fst, snd);
            const auto projectTracks = projectContext->tracks();
            QList<talcs::DspxTrackContext *> tracks;
            switch (config.sourceOption()) {
                case AudioExporterConfig::SO_All:
                    tracks = projectTracks;
                    break;
                case AudioExporterConfig::SO_Selected:
                case AudioExporterConfig::SO_Custom:
                    for (const auto index : config.source()) {
                        tracks.append(projectTracks.at(index));
                    }
                    break;
            }
            if (config.mixingOption() == AudioExporterConfig::MO_Mixed) {
                exporter.setMixedTask(tracks, &ioList[0]);
            } else {
                for (int i = 0; i < tracks.size(); i++) {
                    exporter.addSeparatedTask(tracks[i], &ioList[i]);
                }
            }
            QHash<talcs::DspxTrackContext *, int> sourceIndexMap;
            for (int i = 0; i < projectTracks.size(); ++i)
                sourceIndexMap.insert(projectTracks.at(i), i);

            // deal with audio components
            projectContext->transport()->pause();
            const auto mixerWasOpen = projectContext->preMixer()->isOpen();
            const auto currentBufferSize = projectContext->preMixer()->bufferSize();
            const auto currentSampleRate = projectContext->preMixer()->sampleRate();
            auto restoreMixer = [projectContext, mixerWasOpen, currentBufferSize, currentSampleRate,
                                 this](void *) {
                if (!mixerWasOpen) {
                    projectContext->preMixer()->close();
                    return;
                }
                if (!projectContext->preMixer()->open(currentBufferSize, currentSampleRate))
                    addWarning(tr("Cannot reopen audio after exported"));
            };
            std::unique_ptr<void, decltype(restoreMixer)> _2(this, restoreMixer);
            if (!projectContext->preMixer()->open(
                    1024,
                    config.formatSampleRate())) { // TODO let user configure buffer size in settings
                setErrorString(tr("Cannot start audio exporting"));
                return R_Fail;
            }

            // call listeners
            auto *listener = dynamic_cast<AudioExporterListener *>(projectContext);
            auto callFinish = [&](void *) {
                if (listener)
                    listener->willFinishCallback(this);
            };
            std::unique_ptr<void, decltype(callFinish)> _3(this, callFinish);
            // Restore the original mixer state before notifying listeners.
            std::unique_ptr<void, decltype(restoreMixer)> _4 = std::move(_2);
            if (listener && !listener->willStartCallback(this))
                return R_Fail;

            // start exporting
            connect(
                &exporter, &talcs::DspxProjectAudioExporter::progressChanged, this,
                [sourceIndexMap, this](const double progressRatio, talcs::DspxTrackContext *track) {
                    emit progressChanged(progressRatio, sourceIndexMap.value(track, -1));
                });
            connect(&exporter, &talcs::DspxProjectAudioExporter::clippingDetected, this,
                    [sourceIndexMap, this, d](talcs::DspxTrackContext *track) {
                        const int index = sourceIndexMap.value(track, -1);
                        emit clippingDetected(index, index < 0 ? QString{} : d->trackName(index));
                    });
            const auto ret = exporter.exec();
            if (ret == talcs::DspxProjectAudioExporter::Fail) {
                if (errorString().isEmpty())
                    setErrorString(tr("Internal Error"));
                return R_Fail;
            }
            if (ret == talcs::DspxProjectAudioExporter::Interrupted)
                return R_Abort;
        }

        if (deferPublish)
            return R_Ok;
        return publishInternal(false);
    }

    AudioExporter::Result AudioExporter::publishInternal(const bool allowOverwrite) {
        Q_D(AudioExporter);
        const auto publication =
            publishAudioFiles(d->pendingTemporaryFiles, d->outputPlan, allowOverwrite);
        if (!publication.succeeded()) {
            auto message =
                tr("Cannot publish temporary audio file: %1").arg(publication.failedTarget);
            if (!publication.publishedTargets.isEmpty()) {
                auto pending = d->outputPlan.paths;
                for (const auto &path : publication.publishedTargets)
                    pending.removeOne(path);
                message += tr("\nPublished files:\n%1\nUnpublished files:\n%2")
                               .arg(publication.publishedTargets.join(u'\n'), pending.join(u'\n'));
            }
            setErrorString(message);
            return R_Fail;
        }
        for (const auto &path : publication.remainingTemporaryFiles)
            addWarning(tr("Cannot remove temporary audio export file: %1").arg(path));
        return R_Ok;
    }

    void AudioExporter::cleanUp() {
        Q_D(AudioExporter);
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime || d->lastTaskId.isNull())
            return;
        const auto result =
            runtime->audioExports().cleanup({.expected = runtime->documentVersion(),
                                             .source = Automation::InvocationSource::TrustedGui},
                                            d->lastTaskId);
        if (result)
            d->lastTaskId = {};
    }

    void AudioExporter::cleanUpInternal() {
        Q_D(AudioExporter);
        for (const auto &temporary : std::as_const(d->pendingTemporaryFiles)) {
            if (temporary.stillSameFile())
                QFile::remove(temporary.resolvedPath);
        }
        d->pendingTemporaryFiles.clear();
    }

    void AudioExporter::cancel(const bool isFail, const QString &message) {
        Q_D(AudioExporter);
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime || d->lastTaskId.isNull())
            return;
        if (isFail && !message.isEmpty())
            setErrorString(message);
        runtime->automationTasks().requestCancel(d->exportDocument, d->lastTaskId);
    }

    void AudioExporter::cancelInternal(const bool isFail, const QString &message) {
        Q_D(AudioExporter);
        if (!d->currentExporter)
            return;
        if (isFail)
            setErrorString(message.isEmpty() ? tr("Unknown error") : message);
        d->currentExporter->interrupt(isFail);
    }

    void AudioExporter::addWarning(const QString &message, const int sourceIndex) {
        emit warningAdded(message, sourceIndex);
    }
} // Audio
