#pragma once

#include "QuickDialogWindow.h"
#include <QDialogButtonBox>
#include <optional>

class MessageDialog : public QuickDialogWindow {
    Q_OBJECT
public:
    explicit MessageDialog(const QString &title = {}, const QString &message = {},
                           WindowDialogs::Owner parent = {});

    void setHeading(const QString &heading);
    void setMessage(const QString &message);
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

protected:
    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void appendButton(const QString &text, int buttonId, QDialogButtonBox::ButtonRole role,
                      bool accent);
    void refreshText();
    void fitContent();
    QString m_heading;
    QString m_message;
    QString m_checkBoxText;
    std::optional<int> m_defaultCommand;
    int m_choice = -1;
    bool m_executing = false;
};
