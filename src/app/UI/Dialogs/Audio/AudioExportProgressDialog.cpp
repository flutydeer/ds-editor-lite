#include "AudioExportProgressDialog.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"

#include "Modules/Audio/AudioExporter.h"

#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>

#include <QApplication>
#include <QQuickItem>

#include <utility>

namespace Audio::Internal {

    AudioExportProgressDialog::AudioExportProgressDialog(AudioExporter *exporter,
                                                         WindowDialogs::Owner parent)
        : AudioExportFormWindow(parent), m_phase(tr("Preparing...")),
          m_sourceCount(qMax(1, exporter->dryRun().size())) {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        m_projectName = documentWorkflowController->projectName();
        setTitle(WindowFrameUtils::composeWindowTitle(m_projectName, tr("Export Audio")));
        setHeading(tr("Export Audio"));
        setMinimumWidth(420);
        // Preparation waits for resolver and decoder results. The renderer itself
        // reserves the document once those results have been applied.
        setProjectModal(ProjectModality::InputOnly);
        setShowWithoutActivating();

        setFormMargins({12, 12, 12, 0});
        auto *form = setExportFormSource(QUrl(QStringLiteral("qrc:/ui/export/ExportProgress.qml")),
                                         {{"exporter", QVariant::fromValue(this)}});
        if (!sceneReady())
            return;
        refreshActions();
        // A layout change grows the window only if the current height cannot fit the new minimum.
        connect(form, &QQuickItem::implicitHeightChanged, this,
                &AudioExportProgressDialog::updateMinimumFormHeight);
        connect(this, &QuickFormDialog::formMetricsChanged, this,
                &AudioExportProgressDialog::updateMinimumFormHeight);
        rootObject()->setWidth(minimumWidth());
        updateMinimumFormHeight();
        resize(minimumWidth(), minimumHeight());
        rootObject()->setSize(size());

        connect(this, &QuickFormDialog::commandTriggered, this, [this](int id) {
            switch (static_cast<Action>(id)) {
                case Action::Cancel: requestCancel(); break;
                case Action::OpenFolder: emit openFolderRequested(m_exportedFiles); break;
                case Action::Close: dismissTerminal(); break;
            }
        });

        connect(exporter, &AudioExporter::progressChanged, this,
                [this, exporter](const double ratio, const int sourceIndex) {
                    if (!m_isProgressing) {
                        m_isProgressing = true;
                        setPhase(tr("Exporting..."));
                    }
                    if (exporter->config().mixingOption() == AudioExporterConfig::MO_Mixed ||
                        sourceIndex < 0) {
                        setProgress(ratio * 100.0);
                        return;
                    }
                    m_sourceProgress[sourceIndex] = ratio;
                    double totalRatio = 0;
                    for (const auto value : std::as_const(m_sourceProgress))
                        totalRatio += value;
                    setProgress(totalRatio / m_sourceCount * 100.0);
                });
        connect(exporter, &AudioExporter::inferenceProgressChanged, this,
                [this](const double ratio) {
                    if (m_isProgressing)
                        return;
                    setProgress(ratio * 100.0);
                });
        connect(exporter, &AudioExporter::clippingDetected, this,
                [this](int trackIndex, const QString &trackName) {
                    if (trackIndex < 0) {
                        appendWarning(tr("Clipping is detected"));
                    } else {
                        appendWarning(tr("Clipping is detected in track %L1 \"%2\"")
                                          .arg(trackIndex + 1)
                                          .arg(trackName));
                    }
                });
        connect(exporter, &AudioExporter::warningAdded, this,
                [this](const QString &message, const int sourceIndex) {
                    Q_UNUSED(sourceIndex);
                    appendWarning(message);
                });
    }

    void AudioExportProgressDialog::setPhase(const QString &phase) {
        if (m_phase == phase)
            return;
        m_phase = phase;
        emit phaseChanged();
    }

    void AudioExportProgressDialog::setProgress(double value) {
        if (m_progress == value)
            return;
        m_progress = value;
        emit progressChanged();
    }

    QString AudioExportProgressDialog::warningCountText() const {
        return tr("%Ln warning(s)", nullptr, m_warnings.size());
    }

    bool AudioExportProgressDialog::isTerminal() const {
        return m_uiState == UiState::Succeeded || m_uiState == UiState::Failed;
    }

    void AudioExportProgressDialog::showSuccess(const QStringList &files) {
        m_exportedFiles = files;
        setProgress(100);
        if (!m_warnings.isEmpty()) {
            m_status = TaskGlobal::Warning;
            emit taskStatusChanged();
            setPhase(tr("Export finished with %Ln warning(s)", nullptr, m_warnings.size()));
            QApplication::beep();
        } else {
            setPhase(tr("Export finished"));
        }
        setTitle(WindowFrameUtils::composeWindowTitle(m_projectName, tr("Export finished")));
        setHeading(tr("Export finished"));
        enterTerminalState(UiState::Succeeded);
    }

    void AudioExportProgressDialog::showFailure(const QString &errorString) {
        m_status = TaskGlobal::Error;
        emit taskStatusChanged();
        setPhase(errorString.isEmpty() ? tr("Export failed") : tr("Export failed\n%1").arg(errorString));
        setTitle(WindowFrameUtils::composeWindowTitle(m_projectName, tr("Export failed")));
        setHeading(tr("Export failed"));
        QApplication::beep();
        enterTerminalState(UiState::Failed);
    }

    void AudioExportProgressDialog::dismissAfterCancellation() {
        m_uiState = UiState::Dismissed;
        hide();
        deleteLater();
    }

    void AudioExportProgressDialog::reject() {
        if (m_uiState == UiState::Running) {
            requestCancel();
            return;
        }
        if (isTerminal())
            dismissTerminal();
    }

    void AudioExportProgressDialog::appendWarning(const QString &message) {
        m_warnings.append(message);
        emit warningsChanged();
        QApplication::beep();
    }

    void AudioExportProgressDialog::enterTerminalState(const UiState state) {
        m_uiState = state;
        const bool visible = isVisible();
        if (visible)
            hide();
        setProjectModal(ProjectModality::NonModal);

        refreshActions();
        if (visible)
            show();
    }

    void AudioExportProgressDialog::refreshActions() {
        if (m_uiState == UiState::Running) {
            QList<Command> commands{
                {int(Action::OpenFolder), tr("Open Folder"), DialogCommand::ActionRole, true,
                 false},
                {int(Action::Close), tr("Close"), DialogCommand::RejectRole, false, false},
                {int(Action::Cancel), tr("Cancel"), DialogCommand::RejectRole, false,
                 !m_cancelPending}};
            // Quick preserves insertion order within each role.
            if constexpr (DialogCommand::NativeLayout != DialogCommand::WinLayout)
                commands.swapItemsAt(1, 2);
            setCommands(commands);
            setDefaultCommand(int(Action::Cancel));
            return;
        }
        QList<Command> commands;
        if (m_uiState == UiState::Succeeded) {
            commands.append({int(Action::OpenFolder), tr("Open Folder"),
                             DialogCommand::ActionRole, true});
        }
        commands.append({int(Action::Close), tr("Close"), DialogCommand::RejectRole});
        setCommands(commands);
        setDefaultCommand(commands.first().id);
    }

    void AudioExportProgressDialog::requestCancel() {
        if (m_uiState != UiState::Running || m_cancelPending)
            return;
        m_cancelPending = true;
        refreshActions();
        emit cancelRequested();
    }

    void AudioExportProgressDialog::dismissTerminal() {
        if (!isTerminal())
            return;
        m_uiState = UiState::Dismissed;
        emit dismissed();
        accept();
    }

}
