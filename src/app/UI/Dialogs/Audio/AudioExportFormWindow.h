#pragma once

#include "UI/Dialogs/Base/QuickFormDialog.h"

namespace Audio::Internal {
    class AudioExportFormWindow : public QuickFormDialog {
    public:
        using QuickFormDialog::QuickFormDialog;

        QQuickItem *setExportFormSource(const QUrl &source, QVariantMap properties);

    protected:
        bool event(QEvent *event) override;
        void updateMinimumFormHeight();

    private:
        QUrl warningIcon() const;
    };
}
