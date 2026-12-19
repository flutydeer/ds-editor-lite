#ifndef PROGRESSDIALOG_H
#define PROGRESSDIALOG_H

#include "QuickFormDialog.h"

#include <lite/Tasking/TaskGlobal.h>

class ProgressDialog : public QuickFormDialog {
    Q_OBJECT
    Q_PROPERTY(QPointF progressRange MEMBER m_range NOTIFY progressChanged)
    Q_PROPERTY(double progressValue MEMBER m_progress NOTIFY progressChanged)
    Q_PROPERTY(bool indeterminate MEMBER m_indeterminate NOTIFY progressChanged)
    Q_PROPERTY(int taskStatus MEMBER m_status NOTIFY progressChanged)

public:
    explicit ProgressDialog(bool cancellable = true, bool canHide = true,
                            WindowDialogs::Owner parent = nullptr);

    void forceClose();
    void setProgress(double minimum, double maximum, double value, bool indeterminate,
                     TaskGlobal::Status status = TaskGlobal::Normal);
    void setProgressIndeterminate(bool indeterminate);
    void setCancellationEnabled(bool enabled);

public slots:
    void reject() override;

signals:
    void canceled();
    void progressChanged();

protected:
    virtual void onCanceled();

private:
    void fitHeight();
    void updateCommands();
    bool m_canHide;
    const bool m_hasCancel;
    bool m_cancellable;
    int m_requiredHeight = 0;
    QPointF m_range{0, 100};
    double m_progress = 0;
    bool m_indeterminate = true;
    int m_status = TaskGlobal::Normal;
};

#endif // PROGRESSDIALOG_H
