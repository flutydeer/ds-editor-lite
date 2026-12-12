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
    Q_PROPERTY(QVariantMap formMargins READ pageMargins NOTIFY formMarginsChanged)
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
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;

private:
    void ensureFormShell();
    QVariantMap pageMargins() const;
    void finish(int result);

    QQuickItem *m_form = nullptr;
    DialogSummary m_summary;
    QMargins m_margins{12, 12, 12, 0};
    QList<Command> m_commands;
    std::optional<int> m_defaultCommand;
    int m_result = Rejected;
    bool m_presented = false;
};
