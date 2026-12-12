#pragma once

#include <QQuickView>

class QEventLoop;

class StartupDialog final : public QQuickView {
    Q_OBJECT
    Q_PROPERTY(QString message MEMBER m_message NOTIFY messageChanged)
    Q_PROPERTY(QString details MEMBER m_details NOTIFY detailsChanged)
    Q_PROPERTY(bool canEndPrimary MEMBER m_canEndPrimary NOTIFY recoveryChanged)
    Q_PROPERTY(bool recoveryVisible MEMBER m_recoveryVisible NOTIFY recoveryChanged)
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
    void messageChanged();
    void detailsChanged();
    void recoveryChanged();
    void handoffAction(HandoffAction action);

public slots:
    void chooseHandoffAction(int index);
    void dismiss(bool accepted);

protected:
    void hideEvent(QHideEvent *event) override;

private:
    void fitHeight();

    Kind m_kind;
    QString m_message;
    QString m_details;
    bool m_canEndPrimary = false;
    bool m_recoveryVisible = false;
    QEventLoop *m_modalLoop = nullptr;
    int m_recoveryWidth = 0;
    bool m_accepted = false;
};
