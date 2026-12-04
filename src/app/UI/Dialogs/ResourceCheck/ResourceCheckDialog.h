#ifndef RESOURCECHECKDIALOG_H
#define RESOURCECHECKDIALOG_H

#include "UI/Dialogs/Base/Dialog.h"

// Lists audio resources that need a decision after opening a project.
class ResourceCheckDialog final : public Dialog {
    Q_OBJECT

public:
    explicit ResourceCheckDialog(const QList<int> &missingClipIds,
                                 const QList<int> &unconfirmedClipIds, WindowDialogs::Owner parent = nullptr);
};

#endif // RESOURCECHECKDIALOG_H
