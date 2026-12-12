#ifndef AUDIO_AUDIOEXPORTDIALOG_H
#define AUDIO_AUDIOEXPORTDIALOG_H

#include "Modules/Audio/AudioExporter.h"
#include <array>
#include "Automation/AutomationTypes.h"
#include "AudioExportFormWindow.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QPointer>
#include <memory>

class QShowEvent;
class QQuickWindow;

namespace Core {
    class IProjectWindow;
}

namespace Audio::Internal {
    class AudioExportProgressDialog;

    struct ExportEncoding {
        Q_GADGET
        Q_PROPERTY(int fileType MEMBER fileType)
        Q_PROPERTY(QString suffix MEMBER suffix)
        Q_PROPERTY(QString sampleRate MEMBER sampleRate)
        Q_PROPERTY(int channel MEMBER channel)
        Q_PROPERTY(QStringList encoderChoices MEMBER encoderChoices)
        Q_PROPERTY(int encoderIndex MEMBER encoderIndex)
        Q_PROPERTY(QString quality MEMBER quality)
        Q_PROPERTY(QString encoderTitle MEMBER encoderTitle)
        Q_PROPERTY(int compression MEMBER compression)
        Q_PROPERTY(bool editableQuality MEMBER editableQuality)
        Q_PROPERTY(bool hasCompression MEMBER hasCompression)
    public:
        int fileType = 0;
        QString suffix;
        QString sampleRate;
        int channel = 0;
        QStringList encoderChoices;
        int encoderIndex = 0;
        QString quality;
        QString encoderTitle;
        int compression = 0;
        bool editableQuality = false;
        bool hasCompression = false;
    };

    struct ExportMix {
        Q_GADGET
        Q_PROPERTY(int mixing MEMBER mixing)
        Q_PROPERTY(bool muteSolo MEMBER muteSolo)
        Q_PROPERTY(int source MEMBER source)
        Q_PROPERTY(bool customSelection MEMBER customSelection)
        Q_PROPERTY(QList<int> selectedTracks MEMBER selectedTracks)
    public:
        int mixing = 0;
        bool muteSolo = false;
        int source = 0;
        bool customSelection = false;
        QList<int> selectedTracks;
    };

    struct ExportPreviewFile {
        Q_GADGET
        Q_PROPERTY(QString path MEMBER path)
        Q_PROPERTY(QString warning MEMBER warning)
    public:
        QString path;
        QString warning;
    };

    struct ExportTrackAppearance {
        Q_GADGET
        Q_PROPERTY(int height MEMBER height)
        Q_PROPERTY(QRect check MEMBER check)
        Q_PROPERTY(int textLeft MEMBER textLeft)
    public:
        int height = 0;
        QRect check;
        int textLeft = 0;
        std::array<std::array<QUrl, 2>, 2> icons;

        Q_INVOKABLE QUrl icon(bool enabled, bool selected) const {
            return icons[enabled][selected];
        }
    };

    class AudioExportDialog : public AudioExportFormWindow {
        Q_OBJECT
        Q_PROPERTY(bool advanced READ advanced CONSTANT)
        Q_PROPERTY(ExportEncoding encoding READ encoding NOTIFY encodingChanged)
        Q_PROPERTY(ExportMix mix READ mix NOTIFY mixChanged)
        Q_PROPERTY(int selectionOnlySource READ selectionOnlySource CONSTANT)
        Q_PROPERTY(QString fileName MEMBER m_fileName NOTIFY destinationChanged)
        Q_PROPERTY(QString directory READ directory NOTIFY destinationChanged)
        Q_PROPERTY(QString preview READ preview NOTIFY previewChanged)
        Q_PROPERTY(QString warnings READ warnings NOTIFY previewChanged)
        Q_PROPERTY(QStringList presetNames READ presetNames NOTIFY presetsChanged)
        Q_PROPERTY(int presetIndex MEMBER m_presetSelectionIndex NOTIFY presetsChanged)
        Q_PROPERTY(bool customPreset READ customPreset NOTIFY presetsChanged)
        Q_PROPERTY(QStringList trackNames READ trackNames CONSTANT)
        Q_PROPERTY(QStringList sampleRates READ sampleRates CONSTANT)
        Q_PROPERTY(QString projectName READ projectName CONSTANT)
        Q_PROPERTY(QString projectDirectory READ projectDirectory CONSTANT)
        Q_PROPERTY(bool keepOpen MEMBER m_keepOpen NOTIFY keepOpenChanged)
    public:
        enum class Variant { Simple, Advanced };

        explicit AudioExportDialog(WindowDialogs::Owner parent = nullptr)
            : AudioExportDialog(Variant::Simple, nullptr, parent) {
        }

        explicit AudioExportDialog(Variant variant, WindowDialogs::Owner parent = nullptr)
            : AudioExportDialog(variant, nullptr, parent) {
        }

        explicit AudioExportDialog(Core::IProjectWindow *windowHandle, WindowDialogs::Owner parent = nullptr)
            : AudioExportDialog(Variant::Simple, windowHandle, parent) {
        }

        explicit AudioExportDialog(Variant variant, Core::IProjectWindow *windowHandle,
                                   WindowDialogs::Owner parent = nullptr);
        ~AudioExportDialog() override;

        static void openForOwner(Variant variant, WindowDialogs::Owner owner);
        void setConfiguration(const AudioExporterConfig &config);
        [[nodiscard]] AudioExporterConfig configuration();

        [[nodiscard]] bool advanced() const {
            return m_variant == Variant::Advanced;
        }

        [[nodiscard]] const QStringList &trackNames() const {
            return m_trackNames;
        }

        [[nodiscard]] QStringList sampleRates() const;
        [[nodiscard]] QString projectName() const;
        [[nodiscard]] QString projectDirectory() const;
        Q_INVOKABLE void setFileType(int index);
        Q_INVOKABLE void setChannel(int index);
        Q_INVOKABLE void setSampleRate(const QString &text);
        Q_INVOKABLE void setEncoderOption(int index);
        Q_INVOKABLE void setQuality(const QString &text, bool finished);
        Q_INVOKABLE void setCompression(int level);
        Q_INVOKABLE void setFileName(const QString &text);
        Q_INVOKABLE void setDirectory(const QString &text);
        Q_INVOKABLE void setMixing(int index);
        Q_INVOKABLE void setMuteSolo(bool enabled);
        Q_INVOKABLE void setSourceOption(int index);
        Q_INVOKABLE void setSelectedTracks(const QList<int> &indexes);
        Q_INVOKABLE void selectPreset(int index);
        Q_INVOKABLE void savePreset();
        Q_INVOKABLE void deletePreset();
        Q_INVOKABLE void browseFile();
        Q_INVOKABLE void openAdvancedDialog();
        Q_INVOKABLE int choiceWidth(const QStringList &labels, bool editable, const QFont &font) const;
        Q_INVOKABLE ExportTrackAppearance trackAppearance(qreal devicePixelRatio, const QFont &font,
                                               const QColor &ink) const;
        Q_INVOKABLE QString mnemonic(const QString &label) const;

    signals:
        void exportStarted();
        void exportCanceled();
        void exportFinished();
        void exportFailed();
        void exportDismissed();
        void encodingChanged();
        void mixChanged();
        void destinationChanged();
        void previewChanged();
        void presetsChanged();
        void keepOpenChanged();

    private:
        enum class Action { Export, Cancel, DryRun };
        enum class ExportOutcome { None, Succeeded, Failed };
        const Variant m_variant;
        AudioExporter *m_audioExporter;
        QStringList m_trackNames;
        QString m_fileName;
        ExportEncoding m_encoding;
        ExportMix m_mix;
        int m_presetSelectionIndex = 0;
        QPointer<QQuickWindow> m_presetPrompt;
        bool m_keepOpen = false;
        Automation::DocumentId m_documentId;
        std::unique_ptr<WindowDialogs::DialogExecution> m_warningExecution;
        QPointer<AudioExportProgressDialog> m_progressDialog;
        QStringList m_exportedFiles;
        ExportOutcome m_exportOutcome = ExportOutcome::None;

        void showEvent(QShowEvent *event) override;
        void showOwnedWindow();
        void fitToContent();
        void loadConfiguration();
        int rememberedPresetIndex() const;
        void requestPresetName(const QString &initial);
        void storePreset(const QString &name);
        enum class Change { Encoding, Destination, Mix, All };
        void applyConfig(AudioExporterConfig config, Change change);
        const ExportEncoding &encoding() const { return m_encoding; }
        const ExportMix &mix() const { return m_mix; }
        ExportEncoding describeEncoding(const AudioExporterConfig &config) const;
        ExportMix describeMix(const AudioExporterConfig &config) const;
        int selectionOnlySource() const { return AudioExporterConfig::SO_Selected; }
        QString directory() const { return m_audioExporter->config().fileDirectory(); }
        QString preview() const;
        QString warnings() const;
        QStringList presetNames() const;
        bool customPreset() const;
        QString composedFileName(const AudioExporterConfig &config) const;
        void showDryRunResult();
        void initializeStateMachine();
        void showConfiguration();
        void runExport();
        void confirmExportWarnings(AudioExporter::Warning remaining);
        void startExport();
        void handleProgressDismissed();
        void saveExporterSettings() const;
        void saveLastConfiguration() const;
    };
}

using AudioExportDialog = Audio::Internal::AudioExportDialog;

#endif // AUDIO_AUDIOEXPORTDIALOG_H
