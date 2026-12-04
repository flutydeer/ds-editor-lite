#include "MessageDialog.h"
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

MessageDialog::MessageDialog(const QString &title, const QString &message, WindowDialogs::Owner parent)
    : Dialog(parent) {
    setWindowTitle(title);
    setModal(true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    // The Dialog base does not install a layout on body(); icon rows and the
    // optional checkbox land here. The body itself already carries 12px margins.
    const auto bodyLayout = new QVBoxLayout(body());
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(12);

    setMessage(message);
}

void MessageDialog::showEvent(QShowEvent *event) {
    Dialog::showEvent(event);
    // QWidget's initial size hint can use a different width than the final window
    // (for example when constrained by a narrow screen or an explicit width).
    // Recompute the wrapped text height at the actual width before it is painted.
    layout()->activate();
    const int requiredHeight = layout()->totalHeightForWidth(width());
    if (requiredHeight > height())
        resize(width(), requiredHeight);
}

QCheckBox *MessageDialog::addCheckBox(const QString &text) {
    if (m_checkBox)
        return nullptr;
    m_checkBox = new QCheckBox(text, this);
    if (const auto bodyLayout = qobject_cast<QVBoxLayout *>(body()->layout()))
        bodyLayout->addWidget(m_checkBox);
    return m_checkBox;
}

bool MessageDialog::isCheckBoxChecked() const {
    return m_checkBox && m_checkBox->isChecked();
}

void MessageDialog::addButton(const QString &text, int buttonId, QDialogButtonBox::ButtonRole role) {
    auto *button = new Button(text, this);
    if (buttons.isEmpty())
        button->setDefault(true);
    buttonBar()->addButton(button, role);

    buttons[buttonId] = button;

    connect(button, &QPushButton::clicked, this,
            [this, buttonId] { handleButtonClicked(buttonId); });
}

void MessageDialog::addAccentButton(const QString &text, int buttonId,
                                  QDialogButtonBox::ButtonRole role) {
    auto *button = new AccentButton(text, this);
    if (buttons.isEmpty())
        button->setDefault(true);
    buttonBar()->addButton(button, role);

    buttons[buttonId] = button;

    connect(button, &QPushButton::clicked, this,
            [this, buttonId] { handleButtonClicked(buttonId); });
}

void MessageDialog::handleButtonClicked(const int buttonId) {
    clickedButtonId = buttonId;
    accept();
}

int MessageDialog::exec() {
    Dialog::exec();
    return clickedButtonId;
}
