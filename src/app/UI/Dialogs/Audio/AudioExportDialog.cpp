#include "AudioExportDialog.h"
#include "AudioExportProgressDialog.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "Modules/Audio/AudioSettings.h"

#include <QDialogButtonBox>
#include <QState>
#include <QStateMachine>

#include <lite/GUI/Controls/Toast.h>
#include <lite/Support/ShellUtils.h>

namespace Audio::Internal {

    void AudioExportDialog::loadConfiguration() {
        m_presetSelectionIndex = rememberedPresetIndex();
        const auto lastConfig = AudioSettings::audioExporterLastConfig();
        if (!lastConfig.isEmpty()) {
            m_audioExporter->setConfig(AudioExporterConfig::fromVariantMap(lastConfig));
            return;
        }
        // Without a recorded configuration the export starts from the preset
        // used last, then from the configuration defaults.
        const auto presets = AudioExporter::predefinedPresets();
        if (m_presetSelectionIndex < 0)
            return;
        if (m_presetSelectionIndex < static_cast<int>(presets.size())) {
            m_audioExporter->setConfig(presets.at(m_presetSelectionIndex).second);
            return;
        }
        const auto name =
            AudioExporter::presets().value(m_presetSelectionIndex - int(presets.size()));
        if (!name.isEmpty())
            m_audioExporter->setConfig(AudioExporter::preset(name));
    }

    int AudioExportDialog::rememberedPresetIndex() const {
        Automation::AudioSettingsDto audioSettings;
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>()) {
            const auto snapshot = runtime->settings().getSettings();
            if (snapshot)
                audioSettings = snapshot.get().audio;
        }
        if (!audioSettings.currentAudioExporterPresetIsName)
            return audioSettings.legacyAudioExporterPresetIndex;
        const auto position =
            AudioExporter::presets().indexOf(audioSettings.currentAudioExporterPreset);
        return position < 0 ? -1 : int(AudioExporter::predefinedPresets().size()) + int(position);
    }

    void AudioExportDialog::initializeStateMachine() {
        auto *machine = new QStateMachine(this);
        const auto configuringState = new QState(machine);
        const auto runningState = new QState(machine);
        const auto canceledState = new QState(machine);

        machine->setInitialState(configuringState);
        configuringState->addTransition(this, &AudioExportDialog::exportStarted, runningState);
        runningState->addTransition(this, &AudioExportDialog::exportFinished, configuringState);
        runningState->addTransition(this, &AudioExportDialog::exportFailed, configuringState);
        runningState->addTransition(this, &AudioExportDialog::exportCanceled, canceledState);
        canceledState->addTransition(this, &AudioExportDialog::exportDismissed, configuringState);

        connect(runningState, &QState::entered, this, &QWidget::hide);
        connect(canceledState, &QState::entered, this, [this] {
            Toast::show(tr("Export canceled"));
            m_exportOutcome = ExportOutcome::None;
            showConfiguration();
            emit exportDismissed();
        });
        machine->start();
    }

    void AudioExportDialog::showConfiguration() {
        const auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime || runtime->documentVersion().documentId != m_documentId) {
            reject();
            return;
        }
        setConfiguration(m_audioExporter->config());
        setWindowModality(Qt::WindowModal);
        open();
        raise();
        activateWindow();
    }

    void AudioExportDialog::runExport() {
        const auto warning = m_audioExporter->warning();
        if (warning & AudioExporter::W_LossyFormat) {
            if (!askWarningBeforeExport(AudioExporter::W_LossyFormat, true))
                return;
        }
        if (warning & AudioExporter::W_UnrecognizedTemplate) {
            if (!askWarningBeforeExport(AudioExporter::W_UnrecognizedTemplate, true))
                return;
        }
        if (warning & AudioExporter::W_NoFile) {
            if (!askWarningBeforeExport(AudioExporter::W_NoFile))
                return;
        }
        if (warning & AudioExporter::W_WillOverwrite) {
            if (!askWarningBeforeExport(AudioExporter::W_WillOverwrite))
                return;
        }
        if (warning & AudioExporter::W_DuplicatedFile) {
            if (!askWarningBeforeExport(AudioExporter::W_DuplicatedFile))
                return;
        }

        m_exportedFiles = m_audioExporter->dryRun();
        m_exportOutcome = ExportOutcome::None;
        auto *owner = parentWidget() ? parentWidget()->window() : this;
        const auto progressDialog = new AudioExportProgressDialog(m_audioExporter, owner);
        progressDialog->setAttribute(Qt::WA_ShowWithoutActivating);
        progressDialog->setAttribute(Qt::WA_DeleteOnClose);
        m_progressDialog = progressDialog;

        connect(progressDialog, &AudioExportProgressDialog::cancelRequested, this,
                [this] { m_audioExporter->cancel(); });
        connect(progressDialog, &AudioExportProgressDialog::openFolderRequested, progressDialog,
                [](const QStringList &files) { ShellUtils::revealFiles(files); });
        connect(progressDialog, &AudioExportProgressDialog::dismissed, this,
                &AudioExportDialog::handleProgressDismissed);

        emit exportStarted();
        progressDialog->show();
        m_audioExporter->start([this, progressDialog](AudioExporter::Result ret) {
            m_audioExporter->cleanUp();
            saveExporterSettings();
            if (ret == AudioExporter::R_Ok)
                saveLastConfiguration();

            if (!m_progressDialog || m_progressDialog != progressDialog)
                return;

            switch (ret) {
                case AudioExporter::R_Ok:
                    m_exportOutcome = ExportOutcome::Succeeded;
                    progressDialog->showSuccess(m_exportedFiles);
                    emit exportFinished();
                    break;
                case AudioExporter::R_Abort:
                    m_progressDialog = nullptr;
                    progressDialog->dismissAfterCancellation();
                    emit exportCanceled();
                    break;
                case AudioExporter::R_Fail:
                    m_exportOutcome = ExportOutcome::Failed;
                    progressDialog->showFailure(m_audioExporter->errorString());
                    emit exportFailed();
                    break;
            }
        });
    }

    void AudioExportDialog::handleProgressDismissed() {
        const auto outcome = m_exportOutcome;
        m_exportOutcome = ExportOutcome::None;
        m_progressDialog = nullptr;
        emit exportDismissed();

        if (outcome == ExportOutcome::Succeeded && !m_keepOpen) {
            accept();
        } else {
            showConfiguration();
        }
    }

    void AudioExportDialog::saveExporterSettings() const {
        if (!advanced())
            return;
        const auto builtins = AudioExporter::predefinedPresets().size();
        const auto name = AudioExporter::presets().value(m_presetSelectionIndex - builtins);
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>()) {
            const auto snapshot = runtime->settings().getSettings();
            if (snapshot) {
                auto settings = snapshot.get().audio;
                settings.currentAudioExporterPresetIsName = !name.isEmpty();
                settings.currentAudioExporterPreset = name;
                settings.legacyAudioExporterPresetIndex = m_presetSelectionIndex;
                runtime->settings().updateAudio({}, settings);
            }
        }
    }

    void AudioExportDialog::saveLastConfiguration() const {
        AudioSettings::setAudioExporterLastConfig(m_audioExporter->config().toVariantMap());
    }

    bool AudioExportDialog::askWarningBeforeExport(const AudioExporter::Warning warning,
                                                   const bool canIgnored) {
        if (AudioSettings::audioExporterIgnoredWarningFlag() & warning)
            return true;
        MessageDialog dialog(
            tr("Warning"),
            AudioExporter::warningText(warning)[0] + "\n\n" + tr("Continue to export?"), this);
        constexpr int continueButtonId = 0;
        dialog.setWindowModality(Qt::WindowModal);
        constexpr int cancelButtonId = 1;
        dialog.addAccentButton(tr("Continue"), continueButtonId, QDialogButtonBox::AcceptRole);
        dialog.addButton(tr("Cancel"), cancelButtonId, QDialogButtonBox::RejectRole);
        if (canIgnored)
            dialog.addCheckBox(tr("Don't ask again"));
        if (dialog.exec() == continueButtonId) {
            if (canIgnored && dialog.isCheckBoxChecked())
                AudioSettings::setAudioExporterIgnoredWarningFlag(
                    AudioSettings::audioExporterIgnoredWarningFlag() | warning);
            return true;
        }
        return false;
    }

}
