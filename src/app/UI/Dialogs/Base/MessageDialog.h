#pragma once

#include "QuickDialogWindow.h"
#include <QDialogButtonBox>
#include <optional>

class MessageDialog : public QuickDialogWindow {
    Q_OBJECT
public:
    enum class StatusIcon { None, Information, Warning, Critical };

    explicit MessageDialog(const QString &title = {}, const QString &message = {},
                           WindowDialogs::Owner parent = {});
    static void showNotice(const QString &title, const QString &heading, const QString &message,
                           const QString &closeText, WindowDialogs::Owner parent = {});

    void setHeading(const QString &heading);
    void setMessage(const QString &message);
    void setStatusIcon(StatusIcon icon);
    StatusIcon statusIcon() const { return m_statusIcon; }
    void setDetailedText(const QString &text);
    QString heading() const { return m_heading; }
    QString message() const { return m_message; }
    void addButton(const QString &text, int buttonId, QDialogButtonBox::ButtonRole role);
    void addAccentButton(const QString &text, int buttonId, QDialogButtonBox::ButtonRole role);
    void addCheckBox(const QString &text);
    bool isCheckBoxChecked() const;
    int exec();

signals:
    void buttonChosen(int buttonId);

public slots:
    void choose(int buttonId);
    void reject();
    void setDetailsExpanded(bool expanded);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool event(QEvent *event) override;

private:
    void appendButton(const QString &text, int buttonId, QDialogButtonBox::ButtonRole role,
                      bool accent);
    void refreshText();
    void refreshStatusIcon();
    void fitContent();
    QString m_heading;
    QString m_message;
    QString m_checkBoxText;
    StatusIcon m_statusIcon = StatusIcon::None;
    std::optional<int> m_defaultCommand;
    int m_choice = -1;
};
