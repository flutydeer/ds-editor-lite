#pragma once

#include "QuickDialogWindow.h"
#include "DialogCommand.h"
#include "DialogSummary.h"
#include "UI/Utils/QuickIconSource.h"
#include <functional>

class MessageDialog : public QuickDialogWindow {
    Q_OBJECT
    Q_PROPERTY(DialogSummary summary READ summary NOTIFY summaryChanged)
    Q_PROPERTY(QList<DialogCommand> commands READ commands NOTIFY commandsChanged)
    Q_PROPERTY(int messageBottomMargin MEMBER m_bottomMargin NOTIFY summaryChanged)
    Q_PROPERTY(QString checkBoxText MEMBER m_checkBoxText NOTIFY checkBoxTextChanged)
    Q_PROPERTY(bool choiceChecked MEMBER m_checked)
    Q_PROPERTY(QUrl statusIconSource MEMBER m_iconSource NOTIFY iconChanged)
    Q_PROPERTY(int statusIconSize MEMBER m_iconSize NOTIFY iconChanged)
    Q_PROPERTY(QString detailedText MEMBER m_details NOTIFY detailsChanged)
    Q_PROPERTY(bool detailsExpanded MEMBER m_expanded NOTIFY detailsChanged)

public:
    using StatusIcon = DialogIcon;

    explicit MessageDialog(const QString &title = {}, const QString &message = {},
                           WindowDialogs::Owner parent = {});
    static QString standardButtonText(const char *source);
    static void showNotice(const QString &title, const QString &heading, const QString &message,
                           const QString &closeText, WindowDialogs::Owner parent = {});
    static void confirmDestructive(QuickDialogWindow &owner, const QString &title,
                                   const QString &message, const QString &action,
                                   std::function<void()> confirmed);

    const DialogSummary &summary() const { return m_summary; }
    void setHeading(const QString &heading);
    void setMessage(const QString &message);
    void setStatusIcon(StatusIcon icon);
    StatusIcon statusIcon() const { return m_statusIcon; }
    void setDetailedText(const QString &text);
    QString heading() const { return m_summary.heading; }
    QString message() const { return m_summary.description; }
    const QList<DialogCommand> &commands() const { return m_commands;
    }

    void addButton(const QString &text, int buttonId, DialogCommand::ButtonRole role);
    void addAccentButton(const QString &text, int buttonId, DialogCommand::ButtonRole role);
    void addCheckBox(const QString &text);
    bool isCheckBoxChecked() const { return m_checked; }
    int exec();

signals:
    void commandsChanged();
    void summaryChanged();
    void checkBoxTextChanged();
    void iconChanged();
    void detailsChanged();
    void measureRequested();
    void presented();
    void buttonChosen(int buttonId);

public slots:
    void applyContentSize(int controlsWidth, int extraHeight);
    void choose(int buttonId);
    void reject();
    void setDetailsExpanded(bool expanded);

protected:
    void setMessageBottomMargin(int margin);
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool event(QEvent *event) override;

private:
    void appendButton(const QString &text, int buttonId, DialogCommand::ButtonRole role,
                      bool accent);
    void refreshText();
    void refreshStatusIcon();
    void fitContent() { emit measureRequested(); }
    DialogSummary m_summary;
    int m_bottomMargin = 12;
    QString m_checkBoxText;
    bool m_checked = false;
    QString m_details;
    bool m_expanded = false;
    QUrl m_iconSource;
    int m_iconSize = 0;
    StatusIcon m_statusIcon = StatusIcon::None;
    QList<DialogCommand> m_commands;
    int m_choice = -1;
};
