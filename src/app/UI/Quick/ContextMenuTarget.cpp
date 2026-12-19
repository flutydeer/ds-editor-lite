#include "ContextMenuTarget.h"

#include <QContextMenuEvent>
#include <QQuickWindow>

void ContextMenuTarget::setTarget(QQuickItem *target) {
    if (m_target == target)
        return;
    if (m_target && m_target != m_hitArea)
        m_target->removeEventFilter(this);
    m_target = target;
    if (m_target && m_target != m_hitArea)
        m_target->installEventFilter(this);
    emit targetChanged();
}

void ContextMenuTarget::setHitArea(QQuickItem *hitArea) {
    if (m_hitArea == hitArea)
        return;
    if (m_hitArea && m_hitArea != m_target)
        m_hitArea->removeEventFilter(this);
    m_hitArea = hitArea;
    if (m_hitArea && m_hitArea != m_target)
        m_hitArea->installEventFilter(this);
    emit hitAreaChanged();
}

bool ContextMenuTarget::eventFilter(QObject *watched, QEvent *event) {
    if (!m_target || !m_target->isEnabled() || !m_target->isVisible())
        return false;

    if (event->type() == QEvent::ContextMenu) {
        const auto *context = static_cast<QContextMenuEvent *>(event);
        if (context->reason() == QContextMenuEvent::Keyboard) {
            const auto *focus = m_target->window() ? m_target->window()->activeFocusItem() : nullptr;
            if (focus != m_target && (!focus || !m_target->isAncestorOf(focus)))
                return false;
            event->accept();
            emit keyboardRequested();
        } else {
            // Map before a text input can relocate the request to the caret.
            event->accept();
            emit requested(m_target->mapFromScene(context->pos()));
        }
        return true;
    }

    if (watched == m_target && (event->type() == QEvent::KeyPress ||
                                event->type() == QEvent::ShortcutOverride)) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Menu ||
            (key->key() == Qt::Key_F10 && key->modifiers() == Qt::ShiftModifier)) {
            event->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat())
                emit keyboardRequested();
            return true;
        }
    }
    return false;
}
