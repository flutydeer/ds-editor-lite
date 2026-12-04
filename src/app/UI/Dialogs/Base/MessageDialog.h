#ifndef MESSAGEDIALOG_H
#define MESSAGEDIALOG_H

#include "Dialog.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <QMap>

class MessageDialog : public Dialog {
    Q_OBJECT

public:
    explicit MessageDialog(const QString &title = "", const QString &message = "",
                           WindowDialogs::Owner parent = nullptr);

    void addButton(const QString &text, int buttonId, QDialogButtonBox::ButtonRole role);
    void addAccentButton(const QString &text, int buttonId, QDialogButtonBox::ButtonRole role);

    void addCheckBox(const QString &text);

    [[nodiscard]] bool isCheckBoxChecked() const;

    int exec() override;

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void handleButtonClicked(int buttonId);

private:
    int clickedButtonId = -1;
    QMap<int, Button *> buttons;
    QQuickItem *m_checkBox = nullptr;
};

#endif // MESSAGEDIALOG_H
