#include "RestartDialog.h"

#include "Controller/AppController.h"
#include <QGuiApplication>
#include <QQuickItem>

RestartDialog::RestartDialog(const QString &message, const bool canRestartLater,
                             WindowDialogs::Owner owner)
    : MessageDialog(tr("Information"), message, owner) {
    constexpr int restartNow = 1;
    setMinimumWidth(360);
    bodyItem()->setProperty("messageBottomMargin", 0);
    setHeading(tr("%1 requires a restart").arg(QGuiApplication::applicationDisplayName()));
    addAccentButton(tr("Restart Now"), restartNow, QDialogButtonBox::AcceptRole);
    if (canRestartLater)
        addButton(tr("Restart Later"), 0, QDialogButtonBox::RejectRole);

    auto *controller = appController;
    connect(this, &MessageDialog::buttonChosen, controller, [controller](int choice) {
        if (choice == restartNow)
            controller->restart();
    });
}

void RestartDialog::showPrompt(const QString &message, WindowDialogs::Owner owner) {
    auto *prompt = new RestartDialog(message, true, owner);
    connect(prompt, &QuickDialogWindow::closed, prompt, &QObject::deleteLater);
    prompt->show();
    prompt->requestActivate();
}
