#include "TextContextTarget.h"

#include <QGuiApplication>
#include <QKeySequence>
#include <QQuickWindow>

TextContextTarget::TextContextTarget(QObject *parent) : ContextMenuTarget(parent) {
    connect(this, &ContextMenuTarget::targetChanged, this, [this] { disconnect(m_focusRecovery); });
    connect(this, &ContextMenuTarget::keyboardRequested, this, [this] {
        emit requested(target()->inputMethodQuery(Qt::ImCursorRectangle).toRectF().bottomLeft());
    });
}

QString TextContextTarget::shortcut(QKeySequence::StandardKey key) const {
    return QKeySequence(key).toString(QKeySequence::NativeText);
}

bool TextContextTarget::popupHasFocus(QWindow *popup) const {
    return popup && target() && popup != target()->window() &&
           QGuiApplication::focusWindow() == popup;
}

bool TextContextTarget::restoreEditorFocus(QWindow *popup, bool commandSelected) {
    disconnect(m_focusRecovery);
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
    if (focusedWindow && focusedWindow != owner && focusedWindow != popup &&
        focusedWindow != activationOwner && focusedWindow->isVisible())
        return false;

    const auto *focusedItem = owner->activeFocusItem();
    if (!commandSelected && focusedItem && focusedItem != editor &&
        !focusedItem->isAncestorOf(editor))
        return false;

    // A queued focus event can reach the native popup after it has already closed.
    if (popup && popup != owner && focusedWindow != popup) {
        m_focusRecovery = connect(qGuiApp, &QGuiApplication::focusWindowChanged, this,
                                   [this, hidden = QPointer(popup), commandSelected](QWindow *next) {
            disconnect(m_focusRecovery);
            if (hidden && next == hidden && !hidden->isVisible()) {
                QMetaObject::invokeMethod(this, [this, hidden, commandSelected] {
                    if (hidden && QGuiApplication::focusWindow() == hidden && !hidden->isVisible())
                        restoreEditorFocus(hidden, commandSelected);
                }, Qt::QueuedConnection);
            }
        });
    }
    if (activationOwner && focusedWindow != activationOwner)
        activationOwner->requestActivate();
    editor->forceActiveFocus(Qt::PopupFocusReason);
    return true;
}
