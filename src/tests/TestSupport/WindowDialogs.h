#pragma once

#include <QApplication>
#include <QWidget>
#include <QWindow>

namespace TestSupport {
    template <typename Dialog>
    Dialog *visibleDialogForWindow(const QWindow &owner) {
        for (auto *widget : QApplication::topLevelWidgets()) {
            auto *dialog = qobject_cast<Dialog *>(widget);
            if (dialog && dialog->isVisible() && dialog->windowHandle() &&
                dialog->windowHandle()->transientParent() == &owner)
                return dialog;
        }
        return nullptr;
    }
}
