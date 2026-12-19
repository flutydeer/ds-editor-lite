#ifndef RESTARTDIALOG_H
#define RESTARTDIALOG_H

#include "MessageDialog.h"

class RestartDialog final : public MessageDialog {
    Q_OBJECT

public:
    explicit RestartDialog(const QString &message, bool canRestartLater = true,
                           WindowDialogs::Owner owner = {});
    static void showPrompt(const QString &message, WindowDialogs::Owner owner);
};



#endif // RESTARTDIALOG_H
