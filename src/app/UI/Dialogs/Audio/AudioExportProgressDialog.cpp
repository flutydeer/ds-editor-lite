#include "AudioExportProgressDialog.h"
#include "AudioExportView.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"

#include "Modules/Audio/AudioExporter.h"

#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>

#include <QApplication>
#include <QCloseEvent>
#include <QQmlEngine>
#include <QVBoxLayout>

#include <utility>

namespace Audio::Internal {

    AudioExportProgressDialog::AudioExportProgressDialog(AudioExporter *exporter, WindowDialogs::Owner parent)
        : Dialog(parent), m_phase(tr("Preparing...")),
          m_sourceCount(qMax(1, exporter->config().source().size())) {
        m_projectName = documentWorkflowController->projectName();
        setWindowTitle(WindowFrameUtils::composeWindowTitle(m_projectName, tr("Export Audio")));
        setTitle(tr("Export Audio"));
        setMinimumWidth(420);
        setProjectModal();

        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        m_view = new AudioExportView(QUrl(QStringLiteral("qrc:/ui/export/ExportProgress.qml")),
                                     {{"exporter", QVariant::fromValue(this)}}, body());
        auto *layout = new QVBoxLayout(body());
        layout->setContentsMargins({});
        layout->addWidget(m_view);

        m_openFolderButton = new AccentButton(tr("Open Folder"), this);
        m_openFolderButton->setVisible(false);
        m_openFolderButton->setEnabled(false);
        m_closeButton = new Button(tr("Close"), this);
        m_closeButton->setVisible(false);
        m_closeButton->setEnabled(false);
        m_cancelButton = new Button(tr("Cancel"), this);
        m_cancelButton->setDefault(true);
        buttonBar()->addButton(m_openFolderButton, QDialogButtonBox::ActionRole);
        buttonBar()->addButton(m_closeButton, QDialogButtonBox::RejectRole);
        buttonBar()->addButton(m_cancelButton, QDialogButtonBox::RejectRole);

        connect(m_cancelButton, &QAbstractButton::clicked, this,
                &AudioExportProgressDialog::requestCancel);
        connect(m_closeButton, &QAbstractButton::clicked, this,
                &AudioExportProgressDialog::dismissTerminal);
        connect(m_openFolderButton, &QAbstractButton::clicked, this,
                [this] { emit openFolderRequested(m_exportedFiles); });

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
                    setPhase(tr("Running inference..."));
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

    AudioExportProgressDialog::~AudioExportProgressDialog() {
        delete m_view;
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
        setWindowTitle(WindowFrameUtils::composeWindowTitle(m_projectName, tr("Export finished")));
        setTitle(tr("Export finished"));
        enterTerminalState(UiState::Succeeded);
    }

    void AudioExportProgressDialog::showFailure(const QString &errorString) {
        m_status = TaskGlobal::Error;
        emit taskStatusChanged();
        setPhase(errorString.isEmpty() ? tr("Export failed") : tr("Export failed\n%1").arg(errorString));
        setWindowTitle(WindowFrameUtils::composeWindowTitle(m_projectName, tr("Export failed")));
        setTitle(tr("Export failed"));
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

    void AudioExportProgressDialog::closeEvent(QCloseEvent *event) {
        if (m_uiState == UiState::Running) {
            requestCancel();
            event->ignore();
            return;
        }
        if (isTerminal()) {
            event->accept();
            dismissTerminal();
            return;
        }
        Dialog::closeEvent(event);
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
        setProjectModal(false);

        m_cancelButton->setDefault(false);
        m_cancelButton->setEnabled(false);
        m_cancelButton->setVisible(false);
        m_closeButton->setEnabled(true);
        m_closeButton->setVisible(true);
        m_openFolderButton->setVisible(state == UiState::Succeeded);
        m_openFolderButton->setEnabled(state == UiState::Succeeded);
        if (state == UiState::Succeeded) {
            m_openFolderButton->setDefault(true);
        } else {
            m_closeButton->setDefault(true);
        }
        if (visible)
            show();
    }

    void AudioExportProgressDialog::requestCancel() {
        if (m_uiState != UiState::Running || m_cancelPending)
            return;
        m_cancelPending = true;
        m_cancelButton->setEnabled(false);
        emit cancelRequested();
    }

    void AudioExportProgressDialog::dismissTerminal() {
        if (!isTerminal())
            return;
        m_uiState = UiState::Dismissed;
        emit dismissed();
        done(QDialog::Accepted);
    }

}
