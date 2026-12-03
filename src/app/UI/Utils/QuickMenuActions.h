#pragma once

#include <QAction>
#include <QMenu>
#include <QVariantList>

// The popup reads the original action's label, checked state and enabled state,
// and invokes that same action. Submenus retain their menu order.
inline QVariantList quickMenuActions(const QMenu &menu) {
    QVariantList entries;
    entries.reserve(menu.actions().size());
    for (auto *action : menu.actions()) {
        if (!action->isVisible())
            continue;
        QVariantMap entry{
            {QStringLiteral("command"), QVariant::fromValue(action)},
            {QStringLiteral("separator"), action->isSeparator()}
        };
        if (const auto *children = action->menu())
            entry.insert(QStringLiteral("children"), quickMenuActions(*children));
        entries.append(entry);
    }
    return entries;
}
