#include "AudioExportDialog.h"
#include "AudioExportProgressDialog.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "Modules/Audio/AudioSettings.h"
#include "Modules/Audio/AudioFilePublisher.h"

#include <QState>
#include <QStateMachine>

#include <lite/GUI/Controls/Toast.h>
#include <lite/Support/ObjectContext.h>
#include <lite/Support/ShellUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>

namespace Audio::Internal {

    AudioExportDialog::~AudioExportDialog() {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        if (m_progressDialog && !m_progressDialog->isTerminal())
            m_audioExporter->cancel();
        delete m_progressDialog.data();
    }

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

        connect(canceledState, &QState::entered, this, [this] {
            const SingletonRegistry::Scope scope(ObjectContext::of(this));
            Toast::show(tr("Export canceled"));
            m_exportOutcome = ExportOutcome::None;
            showConfiguration();
            emit exportDismissed();
        });
        machine->start();
    }

    void AudioExportDialog::showConfiguration() {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        const auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime || runtime->documentVersion().documentId != m_documentId) {
            reject();
            return;
        }
        setConfiguration(m_audioExporter->config());
        setModality(Qt::WindowModal);
        show();
        raise();
        requestActivate();
    }

    void AudioExportDialog::runExport() {
        if (m_warningExecution || m_progressDialog)
            return;
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        const auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime || runtime->documentVersion().documentId != m_documentId) {
            reject();
            return;
        }
        QList<Automation::TrackId> trackIds;
        for (const auto *track : appModel->tracks())
            trackIds.append(Automation::TrackId(track->id()));
        if (trackIds != m_trackIds) {
            Toast::show(tr("The tracks have changed. Reopen the export dialog."));
            return;
        }
        const auto plan = m_audioExporter->prepareExport();
        const auto warnings = m_audioExporter->warning();
        emit previewChanged();
        if (!plan.valid()) {
            const auto errors = AudioExporter::warningText(
                warnings & (AudioExporter::W_NoFile | AudioExporter::W_DuplicatedFile));
            Toast::show(errors.isEmpty() ? tr("Please check the export file name and directory.")
                                         : errors.first());
            return;
        }
        m_warningExecution = std::make_unique<WindowDialogs::DialogExecution>(this);
        confirmExportWarnings(warnings, plan);
    }

    void AudioExportDialog::confirmExportWarnings(AudioExporter::Warning remaining,
                                                  const AudioFilePlan &plan) {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        const auto ignored = AudioSettings::audioExporterIgnoredWarningFlag();
        for (const auto flag : {AudioExporter::W_LossyFormat, AudioExporter::W_UnrecognizedTemplate,
                                AudioExporter::W_WillOverwrite}) {
            const bool canIgnore = flag != AudioExporter::W_WillOverwrite;
            if (!remaining.testFlag(flag) || (canIgnore && (ignored & flag)))
                continue;
            remaining.setFlag(flag, false);
            const auto message = AudioExporter::warningText(flag).first() + "\n\n" +
                                 tr("Continue to export?");
            auto *dialog = new MessageDialog(tr("Warning"), message, this);
            dialog->QObject::setParent(this);
            dialog->setModality(Qt::WindowModal);
            constexpr int proceed = 0;
            dialog->addAccentButton(tr("Continue"), proceed, DialogCommand::AcceptRole);
            dialog->addButton(tr("Cancel"), 1, DialogCommand::RejectRole);
            if (canIgnore)
                dialog->addCheckBox(tr("Don't ask again"));
            else
                dialog->setDetailedText(plan.existing.join(QLatin1Char('\n')));
            connect(this, &QWindow::visibleChanged, dialog, [dialog](bool visible) {
                if (!visible)
                    dialog->reject();
            });
            auto chosen = [this, dialog, flag, remaining, canIgnore, plan](int choice) {
                dialog->deleteLater();
                if (choice != proceed || !isVisible()) {
                    m_warningExecution.reset();
                    return;
                }
                const SingletonRegistry::Scope scope(ObjectContext::of(this));
                if (canIgnore && dialog->isCheckBoxChecked())
                    AudioSettings::setAudioExporterIgnoredWarningFlag(
                        AudioSettings::audioExporterIgnoredWarningFlag() | flag);
                confirmExportWarnings(remaining, plan);
            };
            // Let the button release and native sheet dismissal finish before continuing.
            connect(dialog, &MessageDialog::buttonChosen, dialog, std::move(chosen),
                    Qt::QueuedConnection);
            dialog->show();
            return;
        }
        m_warningExecution.reset();
        startExport(plan);
    }

    void AudioExportDialog::startExport(const AudioFilePlan &plan) {
        const QPointer<AudioExportDialog> guard(this);
        m_exportedFiles = plan.paths;
        m_exportOutcome = ExportOutcome::None;
        auto *owner = transientParent() ? transientParent() : this;
        const auto progressDialog = new AudioExportProgressDialog(m_audioExporter, owner);
        if (!progressDialog->sceneReady()) {
            progressDialog->showSceneError();
            delete progressDialog;
            return;
        }
        m_progressDialog = progressDialog;

        ObjectContext::connect(progressDialog, &AudioExportProgressDialog::cancelRequested, this,
                               [this] { m_audioExporter->cancel(); });
        connect(progressDialog, &AudioExportProgressDialog::openFolderRequested, progressDialog,
                [](const QStringList &files) { ShellUtils::revealFiles(files); });
        connect(progressDialog, &AudioExportProgressDialog::dismissed, this,
                &AudioExportDialog::handleProgressDismissed);
        connect(progressDialog, &QuickFormDialog::finished, progressDialog, &QObject::deleteLater);

        hide();
        emit exportStarted();
        if (!guard || !m_progressDialog)
            return;
        progressDialog->show();
        auto finished = [this, progress = m_progressDialog](AudioExporter::Result ret) {
            m_audioExporter->cleanUp();
            saveExporterSettings();
            if (ret == AudioExporter::R_Ok)
                saveLastConfiguration();

            if (!progress || m_progressDialog != progress)
                return;

            switch (ret) {
                case AudioExporter::R_Ok:
                    m_exportOutcome = ExportOutcome::Succeeded;
                    progress->showSuccess(m_exportedFiles);
                    emit exportFinished();
                    break;
                case AudioExporter::R_Abort:
                    m_progressDialog = nullptr;
                    progress->dismissAfterCancellation();
                    emit exportCanceled();
                    break;
                case AudioExporter::R_Fail:
                    m_exportOutcome = ExportOutcome::Failed;
                    progress->showFailure(m_audioExporter->errorString());
                    emit exportFailed();
                    break;
            }
        };
        m_audioExporter->startWithPlan(std::move(finished), &plan);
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

}
