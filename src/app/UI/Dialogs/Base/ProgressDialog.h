#ifndef PROGRESSDIALOG_H
#define PROGRESSDIALOG_H

#include "QuickFormDialog.h"

#include <lite/Tasking/TaskGlobal.h>

class ProgressDialog : public QuickFormDialog {
    Q_OBJECT

public:
    explicit ProgressDialog(bool cancellable = true, bool canHide = true,
                            WindowDialogs::Owner parent = nullptr);

    void forceClose();
    void setProgressRange(double minimum, double maximum) const;
    void setProgressValue(double value) const;
    void setProgressIndeterminate(bool indeterminate) const;
    void setProgressStatus(TaskGlobal::Status status) const;
    void setCancellationEnabled(bool enabled);

public slots:
    void reject() override;

signals:
    void canceled();

protected:
    virtual void onCanceled();

private slots:
    void fitHeight();

private:
    void updateCommands();
    bool m_canHide;
    const bool m_hasCancel;
    bool m_cancellable;
    int m_requiredHeight = 0;
    QQuickItem *m_progressBar = nullptr;
};

#endif // PROGRESSDIALOG_H
