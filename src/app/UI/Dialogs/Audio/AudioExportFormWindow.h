#pragma once

#include "UI/Dialogs/Base/QuickFormDialog.h"

namespace Audio::Internal {
    class AudioExportFormWindow : public QuickFormDialog {
        Q_OBJECT
        Q_PROPERTY(QUrl warningIcon READ warningIcon NOTIFY warningIconChanged)
    public:
        using QuickFormDialog::QuickFormDialog;

        QQuickItem *setExportFormSource(const QUrl &source, QVariantMap properties);

    signals:
        void warningIconChanged();

    protected:
        bool event(QEvent *event) override;
        void updateMinimumFormHeight();

    private:
        QUrl warningIcon() const;
    };
}
