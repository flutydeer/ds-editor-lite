#pragma once

#include "QuickDialogWindow.h"
#include <QDialogButtonBox>
#include <QMargins>
#include <optional>

class QuickFormDialog : public QuickDialogWindow {
    Q_OBJECT
    Q_PROPERTY(QVariantMap dialogColors READ dialogColors NOTIFY dialogColorsChanged)

public:
    enum DialogCode { Rejected, Accepted };
    struct Command {
        int id;
        QString text;
        QDialogButtonBox::ButtonRole role;
        bool accent = false;
        bool enabled = true;
        QString toolTip;
        bool operator==(const Command &) const = default;
    };

    explicit QuickFormDialog(WindowDialogs::Owner owner = {}, Frame frame = Frame::Application);
    void setHeading(const QString &heading);
    void setDescription(const QString &description);
    QString description() const { return m_description; }
    void setFormMargins(const QMargins &margins);
    QQuickItem *setFormSource(const QUrl &source, const QVariantMap &properties = {});
    QQuickItem *formItem() const { return m_form; }
    void setCommands(const QList<Command> &commands);
    void setDefaultCommand(int id);
    int chromeHeight(int preferredWidth = -1) const;
    int exec();
    int result() const { return m_result; }
    QVariantMap dialogColors() const;

public slots:
    virtual void accept();
    virtual void reject();

signals:
    void commandTriggered(int id);
    void accepted();
    void rejected();
    void finished(int result);
    void dialogColorsChanged();
    void formMetricsChanged();

protected:
    void resizeToFormHint();
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;

private:
    void ensureFormShell();
    void updateHeader();
    void updateCommands();
    void finish(int result);
    Q_SLOT void updateFormOrigin();

    QQuickItem *m_form = nullptr;
    QString m_heading;
    QString m_description;
    QMargins m_margins{12, 12, 12, 0};
    QList<Command> m_commands;
    std::optional<int> m_defaultCommand;
    int m_result = Rejected;
    bool m_presented = false;
};
