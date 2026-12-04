#pragma once

#include <QAccessible>
#include <QApplication>
#include <QWidget>
#include <QWindow>

namespace TestSupport {
    inline QAccessibleInterface *visibleControl(QAccessibleInterface *root, QAccessible::Role role) {
        if (!root || !root->isValid() || root->state().invisible)
            return nullptr;
        if (root->role() == role)
            return root;
        for (int index = 0; index < root->childCount(); ++index) {
            if (auto *control = visibleControl(root->child(index), role))
                return control;
        }
        return nullptr;
    }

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
