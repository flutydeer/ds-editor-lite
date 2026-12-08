#ifndef AUDIO_AUDIOEXPORTDIALOG_H
#define AUDIO_AUDIOEXPORTDIALOG_H

#include "Modules/Audio/AudioExporter.h"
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

    class AudioExportDialog : public AudioExportFormWindow {
        Q_OBJECT
        Q_PROPERTY(bool advanced READ advanced CONSTANT)
        Q_PROPERTY(QVariantMap values READ values NOTIFY formChanged)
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

        [[nodiscard]] QVariantMap values() const;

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
        Q_INVOKABLE QVariantMap trackAppearance(qreal devicePixelRatio, const QFont &font,
                                               const QColor &ink) const;
        Q_INVOKABLE QString mnemonic(const QString &label) const;

    signals:
        void exportStarted();
        void exportCanceled();
        void exportFinished();
        void exportFailed();
        void exportDismissed();
        void formChanged();
        void keepOpenChanged();

    private:
        enum class Action { Export, Cancel, DryRun };
        enum class ExportOutcome { None, Succeeded, Failed };
        const Variant m_variant;
        AudioExporter *m_audioExporter;
        QStringList m_trackNames;
        QString m_fileName, m_sampleRateText, m_qualityText;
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
        void applyConfig(AudioExporterConfig config);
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
