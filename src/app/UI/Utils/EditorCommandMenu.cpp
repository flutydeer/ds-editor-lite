#include "EditorCommandMenu.h"

#include "Controller/EditorViewController.h"
#include "UI/Utils/QuickMenu.h"

#include <lite/GUI/Utils/IconUtils.h>

#include <QAction>
#include <QPointer>
#include <QWindow>

QAction *EditorCommandMenu::addAction(QuickMenu &menu, const EditorInteraction::Command command,
                                      const EditorInteraction::Target target,
                                      QWindow *ownerWindow) {
    auto *action = menu.addAction(EditorInteraction::commandText(command));
    const auto iconResource = EditorInteraction::commandIconResource(command);
    if (!iconResource.isEmpty())
        action->setIcon(IconUtils::menuIcon(iconResource));
    action->setShortcuts(EditorInteraction::commandShortcuts(command));
    action->setShortcutContext(Qt::WidgetShortcut);
    const QPointer<QWindow> owner(ownerWindow);
    QObject::connect(action, &QAction::triggered, action, [command, target, owner] {
        editorViewController->requestEditCommand(command, target, owner.data());
    });
    return action;
}
