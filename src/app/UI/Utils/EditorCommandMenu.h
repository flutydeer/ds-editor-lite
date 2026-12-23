#pragma once

#include "Interface/EditorInteraction.h"

class QAction;
class QWindow;
class QuickMenu;

namespace EditorCommandMenu {
    // Creates a context-menu action whose presentation and execution come from
    // the shared editor command definition.
    QAction *addAction(QuickMenu &menu, EditorInteraction::Command command,
                       EditorInteraction::Target target, QWindow *ownerWindow);
}
