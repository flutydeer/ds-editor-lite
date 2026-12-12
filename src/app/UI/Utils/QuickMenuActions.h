#pragma once

#include "QuickMenu.h"
#include <QAction>
#include <QPointer>

// Keep the action live while the menu is open. A refreshed list may retire it.
struct QuickMenuEntry {
    Q_GADGET
    Q_PROPERTY(QAction *command READ command)
    Q_PROPERTY(bool separator READ separator)
    Q_PROPERTY(bool hasChildren MEMBER hasChildren)
    Q_PROPERTY(QList<QuickMenuEntry> children MEMBER children)
public:
    QPointer<QAction> action;
    bool hasChildren = false;
    QList<QuickMenuEntry> children;

    QAction *command() const { return action; }
    bool separator() const { return !action || action->isSeparator(); }
    bool operator==(const QuickMenuEntry &) const = default;
};

inline QList<QuickMenuEntry> quickMenuActions(const QuickMenu &menu) {
    QList<QuickMenuEntry> entries;
    for (auto *action : menu.actions()) {
        if (!action->isVisible())
            continue;
        QuickMenuEntry entry{action};
        if (const auto *children = QuickMenu::fromAction(action)) {
            entry.hasChildren = true;
            entry.children = quickMenuActions(*children);
        }
        entries.append(entry);
    }
    return entries;
}
