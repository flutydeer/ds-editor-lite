#ifndef AUDIO_AUDIOEXPORTPROGRESSDIALOG_H
#define AUDIO_AUDIOEXPORTPROGRESSDIALOG_H

#include "UI/Dialogs/Base/Dialog.h"

#include <QHash>
#include <QStringList>
#include <lite/Tasking/TaskGlobal.h>

class AccentButton;
class Button;
class QCloseEvent;

namespace Audio {
    class AudioExporter;
}

namespace Audio::Internal {
    class AudioExportView;

    class AudioExportProgressDialog : public Dialog {
        Q_OBJECT
        Q_PROPERTY(QString phase READ phase NOTIFY phaseChanged)
        Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
        Q_PROPERTY(int taskStatus READ taskStatus NOTIFY taskStatusChanged)
        Q_PROPERTY(QStringList warnings READ warnings NOTIFY warningsChanged)
        Q_PROPERTY(QString warningCountText READ warningCountText NOTIFY warningsChanged)

    public:
        explicit AudioExportProgressDialog(AudioExporter *exporter, WindowDialogs::Owner parent = nullptr);
        ~AudioExportProgressDialog() override;

        QString phase() const { return m_phase; }
        double progress() const { return m_progress; }
        int taskStatus() const { return m_status; }
        const QStringList &warnings() const { return m_warnings; }
        QString warningCountText() const;

        [[nodiscard]] bool isTerminal() const;
        void showSuccess(const QStringList &files);
        void showFailure(const QString &errorString);
        void dismissAfterCancellation();

    public slots:
        void reject() override;

    signals:
        void cancelRequested();
        void openFolderRequested(const QStringList &files);
        void dismissed();
        void phaseChanged();
        void progressChanged();
        void taskStatusChanged();
        void warningsChanged();

    protected:
        void closeEvent(QCloseEvent *event) override;

    private:
        enum class UiState { Running, Succeeded, Failed, Dismissed };

        UiState m_uiState = UiState::Running;
        AudioExportView *m_view;
        QString m_phase;
        double m_progress = 0;
        TaskGlobal::Status m_status = TaskGlobal::Normal;
        QStringList m_warnings;
        AccentButton *m_openFolderButton;
        Button *m_closeButton;
        Button *m_cancelButton;
        QStringList m_exportedFiles;
        QString m_projectName;
        QHash<int, double> m_sourceProgress;
        int m_sourceCount;
        bool m_isProgressing = false;
        bool m_cancelPending = false;

        void appendWarning(const QString &message);
        void setPhase(const QString &phase);
        void setProgress(double value);
        void enterTerminalState(UiState state);
        void requestCancel();
        void dismissTerminal();
    };

}

#endif // AUDIO_AUDIOEXPORTPROGRESSDIALOG_H
