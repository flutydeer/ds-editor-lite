#ifndef RESOURCECHECKDIALOG_H
#define RESOURCECHECKDIALOG_H

#include "UI/Dialogs/Base/QuickFormDialog.h"

// Lists audio resources that need a decision after opening a project.
class ResourceCheckDialog final : public QuickFormDialog {
    Q_OBJECT

public:
    explicit ResourceCheckDialog(const QList<int> &missingClipIds,
                                 const QList<int> &unconfirmedClipIds,
                                 WindowDialogs::Owner owner = {});
};

#endif // RESOURCECHECKDIALOG_H
