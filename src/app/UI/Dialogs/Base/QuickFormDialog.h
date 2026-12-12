#pragma once

#include "QuickDialogWindow.h"
#include "DialogCommand.h"
#include "DialogSummary.h"
#include <QMargins>
#include <optional>

class QuickFormDialog : public QuickDialogWindow {
    Q_OBJECT
    Q_PROPERTY(DialogSummary summary READ summary NOTIFY summaryChanged)
    Q_PROPERTY(QList<DialogCommand> commands READ commands NOTIFY commandsChanged)
    Q_PROPERTY(int leftMargin READ leftMargin NOTIFY formMarginsChanged)
    Q_PROPERTY(int topMargin READ topMargin NOTIFY formMarginsChanged)
    Q_PROPERTY(int rightMargin READ rightMargin NOTIFY formMarginsChanged)
    Q_PROPERTY(int bottomMargin READ bottomMargin NOTIFY formMarginsChanged)
    Q_PROPERTY(int defaultCommand READ defaultCommand NOTIFY commandsChanged)

public:
    enum DialogCode { Rejected, Accepted };
    using Command = DialogCommand;

    explicit QuickFormDialog(WindowDialogs::Owner owner = {}, Frame frame = Frame::Application);
    const DialogSummary &summary() const { return m_summary; }
    void setHeading(const QString &heading);
    void setDescription(const QString &description);
    QString description() const { return m_summary.description; }
    void setFormMargins(const QMargins &margins);
    Q_INVOKABLE void attachForm(QQuickItem *pane, int buttonLayout);
    Q_INVOKABLE void updateChrome(int footerHeight);
    Q_INVOKABLE void setContentMinimum(qreal width, qreal height);
    QSize contentMinimum() const { return m_contentMinimum; }
    QQuickItem *setFormSource(const QUrl &source, const QVariantMap &properties = {});
    QQuickItem *formItem() const { return m_form; }
    const QList<Command> &commands() const { return m_commands; }
    int defaultCommand() const;
    void setCommands(const QList<Command> &commands);
    void setDefaultCommand(int id);
    int chromeHeight(int preferredWidth = -1) const;
    int exec();
    int result() const { return m_result; }

public slots:
    virtual void accept();
    virtual void reject();

signals:
    void commandsChanged();
    void summaryChanged();
    void commandTriggered(int id);
    void accepted();
    void rejected();
    void finished(int result);
    void formMetricsChanged();
    void formMarginsChanged();

protected:
    void resizeToFormHint();
    int commandLayout() const { return m_commandLayout; }
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;

private:
    void ensureFormShell();
    int leftMargin() const { return m_margins.left(); }
    int topMargin() const { return m_margins.top(); }
    int rightMargin() const { return m_margins.right(); }
    int bottomMargin() const { return m_margins.bottom(); }
    void finish(int result);

    QQuickItem *m_formPane = nullptr;
    int m_commandLayout = 0;
    int m_footerHeight = 0;
    QSize m_contentMinimum{0, 0};
    QQuickItem *m_form = nullptr;
    DialogSummary m_summary;
    QMargins m_margins{12, 12, 12, 0};
    QList<Command> m_commands;
    std::optional<int> m_defaultCommand;
    int m_result = Rejected;
    bool m_presented = false;
};
