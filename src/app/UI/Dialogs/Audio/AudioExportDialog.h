#ifndef AUDIO_AUDIOEXPORTDIALOG_H
#define AUDIO_AUDIOEXPORTDIALOG_H

#include "Modules/Audio/AudioExporter.h"
#include "Automation/AutomationTypes.h"

#include "UI/Dialogs/Base/Dialog.h"

#include <QPointer>

class QShowEvent;

namespace Audio {
    class AudioExporter;
}

namespace Core {
    class IProjectWindow;
}

class QLabel;
class QLineEdit;
class QComboBox;
class QPushButton;
class QListWidget;
class QCheckBox;
class QScrollArea;
class QStateMachine;
class QVBoxLayout;
class QIntValidator;
class Button;
class ComboBox;
class OptionListCard;
class OptionsCardItem;
class SwitchButton;
class ToolButton;

namespace Audio::Internal {

    class AudioExportProgressDialog;

    // Two entry points edit the same configuration. Both variants carry the format
    // card, the output file card and the preview, while the advanced variant adds
    // presets, the track list with mute and solo, the file name template tools, the
    // dry run and the keep-open option.
    class AudioExportDialog : public Dialog {
        Q_OBJECT
    public:
        enum class Variant { Simple, Advanced };

        explicit AudioExportDialog(QWidget *parent = nullptr)
            : AudioExportDialog(Variant::Simple, nullptr, parent) {
        }
        explicit AudioExportDialog(Variant variant, QWidget *parent = nullptr)
            : AudioExportDialog(variant, nullptr, parent) {
        }
        explicit AudioExportDialog(Core::IProjectWindow *windowHandle, QWidget *parent = nullptr)
            : AudioExportDialog(Variant::Simple, windowHandle, parent) {
        }
        explicit AudioExportDialog(Variant variant, Core::IProjectWindow *windowHandle,
                                   QWidget *parent = nullptr);
        ~AudioExportDialog() override;

        //! Applies a configuration handed over by the other variant.
        void setConfiguration(const AudioExporterConfig &config);
        //! The configuration as shown, with the pending edits applied.
        [[nodiscard]] AudioExporterConfig configuration();

    signals:
        void exportStarted();
        void exportCanceled();
        void exportFinished();
        void exportFailed();
        void exportDismissed();

    private:
        enum class ExportOutcome { None, Succeeded, Failed };

        // The encoder row edits one parameter whose meaning depends on the file
        // type (see AudioExporterConfig::mp3BitratesForSampleRate).
        enum class EncoderParameter { None, BitDepth, Quality, Bitrate };

        const Variant m_variant;

        // Window chrome, built once.
        QPushButton *m_advancedLink;
        QScrollArea *m_cardsScroll;
        QWidget *m_warningCard;
        QLabel *m_warningLabel;
        Button *m_dryRunButton;
        QIntValidator *m_qualityValidator;

        // Cards of the variant. Widgets the simple variant does not offer stay
        // null.
        OptionListCard *m_presetCard;
        OptionListCard *m_mixerCard;
        OptionListCard *m_formatCard;
        OptionListCard *m_outputCard;

        ComboBox *m_presetComboBox;
        QPushButton *m_presetDeleteButton;
        ComboBox *m_fileTypeComboBox;
        ComboBox *m_formatSampleRateComboBox;
        ComboBox *m_formatMonoComboBox;
        OptionsCardItem *m_encoderItem;
        ComboBox *m_encoderComboBox;
        EncoderParameter m_encoderParameter = EncoderParameter::None;
        OptionsCardItem *m_compressionItem;
        ComboBox *m_compressionComboBox;
        QLineEdit *m_fileNameEdit;
        QLabel *m_fileNameSuffixLabel;
        QLineEdit *m_fileDirectoryEdit;
        ComboBox *m_mixingOptionComboBox;
        QLabel *m_fileNamePreviewLabel;
        QCheckBox *m_keepOpenCheckBox;
        SwitchButton *m_enableMuteSoloSwitch;
        ComboBox *m_sourceComboBox;
        QListWidget *m_sourceListWidget;

        int m_presetSelectionIndex = 0;

        AudioExporter *m_audioExporter;
        Automation::DocumentId m_documentId;
        QStateMachine *m_stateMachine;
        QPointer<AudioExportProgressDialog> m_progressDialog;
        QStringList m_exportedFiles;
        ExportOutcome m_exportOutcome = ExportOutcome::None;

        static QStringList projectTrackList();

        void buildChrome();
        OptionListCard *createPresetCard();
        OptionListCard *createMixerCard();
        OptionListCard *createFormatCard();
        OptionListCard *createOutputCard(bool includeMixingOption);
        void rebuildCards();
        [[nodiscard]] bool advanced() const {
            return m_variant == Variant::Advanced;
        }
        void openAdvancedDialog();
        void showEvent(QShowEvent *event) override;
        bool eventFilter(QObject *watched, QEvent *event) override;
        void fitToContent();
        void loadConfiguration();
        [[nodiscard]] int rememberedPresetIndex() const;

        void repopulateEncoderParameter();
        void commitEncoderText();
        void updateCompressionRow();
        void updateFileNameSuffix();

        QString composedFileName() const;
        void updatePreview();
        void updateWarningCard();

        void browseFile();
        void showDryRunResult();
        void updateConfig();
        void updateView();
        void initializeStateMachine();
        void showConfiguration();

        bool skipUpdateFlag = false;

        void runExport();
        void handleProgressDismissed();
        void saveExporterSettings() const;
        void saveLastConfiguration() const;

        bool askWarningBeforeExport(AudioExporter::Warning warning, bool canIgnored = false);
    };

}

using AudioExportDialog = Audio::Internal::AudioExportDialog;

#endif // AUDIO_AUDIOEXPORTDIALOG_H
