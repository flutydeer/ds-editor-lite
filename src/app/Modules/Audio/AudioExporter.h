#ifndef AUDIO_AUDIOEXPORTER_H
#define AUDIO_AUDIOEXPORTER_H

#include <QObject>
#include <QSharedData>

#include <TalcsCore/ErrorStringProvider.h>

namespace Core {
    class IProjectWindow;
}

class AppModel;

namespace talcs {
    class DspxProjectContext;
}

namespace Automation {
    class AudioExportJobAdapter;
}

namespace Audio {


    namespace Internal {
        class AudioExportDialog;
        struct AudioFilePlan;
    }

    class AudioExporter;

    class AudioExporterConfigData;
    class AudioExporterPrivate;

    class AudioExporterConfig {
    public:
        AudioExporterConfig();
        AudioExporterConfig(const AudioExporterConfig &) noexcept;
        AudioExporterConfig &operator=(const AudioExporterConfig &) noexcept;
        ~AudioExporterConfig();

        QString fileName() const;
        void setFileName(const QString &);

        QString fileDirectory() const;
        void setFileDirectory(const QString &);

        enum FileType {
            FT_Wav,
            FT_Flac,
            FT_OggVorbis,
            FT_Mp3,
        };

        FileType fileType() const;
        void setFileType(FileType);

        bool formatMono() const;
        void setFormatMono(bool);

        [[nodiscard]] static QStringList formatOptionsOfType(FileType type);
        [[nodiscard]] static QString extensionOfType(FileType type);

        int formatOption() const;
        void setFormatOption(int);

        int formatQuality() const;
        void setFormatQuality(int);

        // FLAC compression level in [0, 8]. It trades file size against encoding
        // time and does not affect the decoded signal.
        int formatCompression() const;
        void setFormatCompression(int);

        // MPEG Layer III constant bitrate in kbps.
        int formatBitrate() const;
        void setFormatBitrate(int);

        // Encoders behind SFC_SET_COMPRESSION_LEVEL map a level in [0, 1] onto
        // the per-format parameter, and MPEG Layer III runs through LAME in
        // constant bitrate mode. These helpers keep the dialog's choices and the
        // exporter's level in agreement, including the MPEG-1/2/2.5 bitrate
        // families that the sample rate selects.
        [[nodiscard]] static QList<int> mp3BitratesForSampleRate(double sampleRate);
        [[nodiscard]] static int mp3BitrateForSampleRate(int bitrate, double sampleRate);
        [[nodiscard]] static double mp3CompressionLevel(int bitrate, double sampleRate);

        double formatSampleRate() const;
        void setFormatSampleRate(double);

        enum MixingOption {
            MO_Mixed,
            MO_Separated,
            MO_SeparatedThruMaster,
        };

        MixingOption mixingOption() const;
        void setMixingOption(MixingOption);

        bool isMuteSoloEnabled() const;
        void setMuteSoloEnabled(bool);

        enum SourceOption {
            SO_All,
            SO_Selected,
            SO_Custom,
        };

        SourceOption sourceOption() const;
        void setSourceOption(SourceOption);

        QList<int> source() const;
        void setSource(const QList<int> &);

        enum TimeRange {
            TR_All,
            TR_LoopSection,
        };

        TimeRange timeRange() const;
        void setTimeRange(TimeRange);

        QVariantMap toVariantMap() const;
        [[nodiscard]] static AudioExporterConfig fromVariantMap(const QVariantMap &map);

        bool operator==(const AudioExporterConfig &other) const;

    private:
        QSharedDataPointer<AudioExporterConfigData> d;
    };

    class AudioExporterListener {
    public:
        virtual bool willStartCallback(AudioExporter *exporter) = 0;
        virtual void willFinishCallback(AudioExporter *exporter) = 0;
    };

    class AudioExporter : public QObject, public talcs::ErrorStringProvider {
        Q_OBJECT
        Q_DECLARE_PRIVATE(AudioExporter)
        friend class Internal::AudioExportDialog;
        friend class Automation::AudioExportJobAdapter;

    public:
        explicit AudioExporter(Core::IProjectWindow *window, QObject *parent = nullptr);
        ~AudioExporter() override;

        Core::IProjectWindow *windowHandle() const;

        [[nodiscard]] static QStringList presets();
        [[nodiscard]] static QList<QPair<QString, AudioExporterConfig>> predefinedPresets();
        [[nodiscard]] static AudioExporterConfig preset(const QString &name);
        static void addPreset(const QString &name, const AudioExporterConfig &config);
        static bool removePreset(const QString &name);


        void setConfig(const AudioExporterConfig &config);
        AudioExporterConfig config() const;

        enum WarningFlag {
            W_NoFile = 0x0001,
            W_DuplicatedFile = 0x0002,
            W_WillOverwrite = 0x0004,
            W_UnrecognizedTemplate = 0x0008,
            W_LossyFormat = 0x00010,
        };
        Q_DECLARE_FLAGS(Warning, WarningFlag)
        Warning warning() const;
        [[nodiscard]] static QStringList warningText(Warning warning);

        QStringList dryRun() const;

        enum Result {
            R_Ok,
            R_Fail,
            R_Abort,
        };

        Result exec();
        void start(std::function<void(Result)> finished);
        void cleanUp();

        void cancel(bool isFail = false, const QString &message = {});
        void addWarning(const QString &message, int sourceIndex = -1);

    signals:
        void progressChanged(double progressRatio, int sourceIndex);
        void inferenceProgressChanged(double progressRatio);
        void clippingDetected(int trackIndex, const QString &trackName);
        void warningAdded(const QString &message, int sourceIndex);

    private:
        [[nodiscard]] Internal::AudioFilePlan prepareExport();
        void startWithPlan(std::function<void(Result)> finished,
                           const Internal::AudioFilePlan *confirmed);
        void configureAutomationBackend(AppModel *model, QString projectPath,
                                        talcs::DspxProjectContext *projectContext);
        void setConfigInternal(const AudioExporterConfig &config);
        [[nodiscard]] Warning warningInternal() const;
        [[nodiscard]] QStringList dryRunInternal() const;
        [[nodiscard]] QString projectDirectoryInternal() const;
        Result execInternal(bool deferPublish);
        Result publishInternal(bool allowOverwrite);
        void cleanUpInternal();
        void cancelInternal(bool isFail, const QString &message);

        QScopedPointer<AudioExporterPrivate> d_ptr;
    };

} // Audio

using AudioExporter = Audio::AudioExporter;
using AudioExporterConfig = Audio::AudioExporterConfig;

#endif // AUDIO_AUDIOEXPORTER_H
