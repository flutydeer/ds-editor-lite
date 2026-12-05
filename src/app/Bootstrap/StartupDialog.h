#pragma once

#include <QQuickView>

class StartupDialog final : public QQuickView {
    Q_OBJECT
public:
    enum class Kind { Handoff, Information, Critical, ConfirmWarning };
    enum class HandoffAction { KeepWaiting, CancelPending, CopyDiagnostics, EndAndRetry };

    StartupDialog(Kind kind, const QString &title, const QString &message,
                  QWindow *owner = nullptr);

    void setMessage(const QString &message);
    void setDetails(const QString &details);
    void setRecoveryActions(bool visible, bool canEndPrimary);
    bool exec();

signals:
    void handoffAction(HandoffAction action);

public slots:
    void chooseHandoffAction(int index);
    void dismiss(bool accepted);

private:
    void fitHeight();

    Kind m_kind;
    int m_recoveryWidth = 0;
    bool m_accepted = false;
};
