#pragma once

#include "QuickMenu.h"
#include <QAction>
#include <QPointer>

// Keep the action live while the menu is open. A refreshed list may retire it.
struct QuickMenuEntry {
    Q_GADGET
    Q_PROPERTY(QAction *command READ command)
    Q_PROPERTY(bool separator READ separator)
    Q_PROPERTY(bool hasChildren READ hasChildren)
    Q_PROPERTY(QList<QuickMenuEntry> children READ children)
public:
    QPointer<QAction> action;

    QAction *command() const { return action; }
    bool separator() const { return !action || action->isSeparator(); }
    bool hasChildren() const { return QuickMenu::fromAction(action) != nullptr; }
    QList<QuickMenuEntry> children() const;
};

inline QList<QuickMenuEntry> quickMenuActions(const QuickMenu &menu) {
    QList<QuickMenuEntry> entries;
    for (auto *action : menu.actions()) {
        if (!action->isVisible())
            continue;
        entries.append(QuickMenuEntry{action});
    }
    return entries;
}

inline QList<QuickMenuEntry> QuickMenuEntry::children() const {
    if (const auto *menu = QuickMenu::fromAction(action))
        return quickMenuActions(*menu);
    return {};
}
