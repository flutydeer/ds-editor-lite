#pragma once

#include <lite/GUI/Utils/WindowDialogs.h>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>

namespace PopupFocus {
    // The press that dismissed a popup may have focused another control. Taking
    // focus back between press and release cancels that control's click.
    inline bool canRestore(const QQuickItem &target) {
        const auto *scene = target.window();
        if (!scene || !target.isVisible() || !target.isEnabled())
            return false;
        const auto *focus = scene->activeFocusItem();
        return !focus || focus == &target || focus->isAncestorOf(&target) || !focus->isVisible();
    }

    inline void restore(QWindow *owner, QQuickItem *target) {
        if (!owner || !owner->isVisible() || WindowDialogs::blocks(*owner))
            return;
        const auto *active = QGuiApplication::focusWindow();
        // Keep the generic native-popup guard for any remaining standalone
        // popup windows. Popup.Item restoration is handled by Qt Quick's
        // lastActiveFocusItem chain before this helper runs.
        if (active && active != owner && (active->type() != Qt::Popup || active->isVisible()))
            return;
        if (target && canRestore(*target))
            target->forceActiveFocus(Qt::PopupFocusReason);
        if (active != owner && QGuiApplication::applicationState() == Qt::ApplicationActive)
            owner->requestActivate();
    }
}
