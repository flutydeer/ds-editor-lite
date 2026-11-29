#include "ExtractionErrorDialog.h"

#include "UI/Dialogs/Base/Dialog.h"

#include <lite/GUI/Controls/AccentButton.h>

namespace Extractors {

    void showErrorDialog(const QString &title, const QString &closeText, const QString &message) {
        auto *dialog = new Dialog(Dialog::globalParent());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setAttribute(Qt::WA_ShowWithoutActivating);
        dialog->setTitle(title);
        dialog->setMessage(message);
        const auto close = new AccentButton(closeText);
        QObject::connect(close, &Button::clicked, dialog, &Dialog::accept);
        dialog->setPositiveButton(close, QDialogButtonBox::RejectRole);
        dialog->show();
    }

}
