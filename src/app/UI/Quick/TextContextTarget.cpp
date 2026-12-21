#include "TextContextTarget.h"
#include "UI/Utils/PopupFocus.h"

#include <QGuiApplication>
#include <QKeySequence>
#include <QQuickWindow>

TextContextTarget::TextContextTarget(QObject *parent) : ContextMenuTarget(parent) {
    connect(this, &ContextMenuTarget::keyboardRequested, this, [this] {
        emit requested(target()->inputMethodQuery(Qt::ImCursorRectangle).toRectF().bottomLeft());
    });
}

QString TextContextTarget::shortcut(QKeySequence::StandardKey key) const {
    return QKeySequence(key).toString(QKeySequence::NativeText);
}

bool TextContextTarget::restoreEditorFocus(bool commandSelected) {
    auto *editor = target();
    if (!editor || !editor->isVisible() || !editor->isEnabled())
        return false;
    auto *owner = editor->window();
    if (!owner || !owner->isVisible() ||
        QGuiApplication::applicationState() != Qt::ApplicationActive)
        return false;

    auto *activationOwner = owner->flags().testFlag(Qt::WindowDoesNotAcceptFocus)
                                ? owner->transientParent() : owner;
    auto *focusedWindow = QGuiApplication::focusWindow();
    if (focusedWindow && focusedWindow != owner && focusedWindow != activationOwner &&
        focusedWindow->isVisible())
        return false;

    if (!commandSelected && !PopupFocus::canRestore(*editor))
        return false;

    if (activationOwner && focusedWindow != activationOwner)
        activationOwner->requestActivate();
    editor->forceActiveFocus(Qt::PopupFocusReason);
    return true;
}
