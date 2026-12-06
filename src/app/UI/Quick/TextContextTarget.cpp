#include "TextContextTarget.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QKeySequence>
#include <QPalette>
#include <QQuickWindow>
#include <utility>

TextContextTarget::TextContextTarget(QObject *parent) : QObject(parent) {
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TextContextTarget::colorsChanged);
}

void TextContextTarget::setEditor(QQuickItem *editor) {
    if (m_editor == editor)
        return;
    disconnect(m_focusRecovery);
    if (m_editor && m_editor != m_hitArea)
        m_editor->removeEventFilter(this);
    m_editor = editor;
    if (m_editor && m_editor != m_hitArea)
        m_editor->installEventFilter(this);
    emit editorChanged();
}

void TextContextTarget::setHitArea(QQuickItem *hitArea) {
    if (m_hitArea == hitArea)
        return;
    if (m_hitArea && m_hitArea != m_editor)
        m_hitArea->removeEventFilter(this);
    m_hitArea = hitArea;
    if (m_hitArea && m_hitArea != m_editor)
        m_hitArea->installEventFilter(this);
    emit hitAreaChanged();
}

QVariantMap TextContextTarget::colors() const {
    const auto *theme = ThemeManager::instance();
    const auto palette = QGuiApplication::palette();
    const std::pair<const char *, QPalette::ColorRole> roles[] = {
        {"surface.popup", QPalette::Window},
        {"text.primary", QPalette::WindowText},
        {"text.secondary", QPalette::PlaceholderText},
        {"border.subtle", QPalette::Mid},
        {"control.border.default", QPalette::Mid},
        {"control.foreground.disabled", QPalette::WindowText},
        {"control.fill.hover", QPalette::AlternateBase},
    };
    QVariantMap result;
    for (const auto &[name, role] : roles) {
        const auto key = QString::fromLatin1(name);
        const auto color = theme->semanticColor(key);
        const auto group = key == QStringLiteral("control.foreground.disabled")
                               ? QPalette::Disabled : QPalette::Active;
        result.insert(key, color.isValid() ? color : palette.color(group, role));
    }
    return result;
}

QVariantMap TextContextTarget::shortcuts() const {
    const auto text = [](QKeySequence::StandardKey key) {
        return QKeySequence(key).toString(QKeySequence::NativeText);
    };
    return {{QStringLiteral("undo"), text(QKeySequence::Undo)},
            {QStringLiteral("redo"), text(QKeySequence::Redo)},
            {QStringLiteral("cut"), text(QKeySequence::Cut)},
            {QStringLiteral("copy"), text(QKeySequence::Copy)},
            {QStringLiteral("paste"), text(QKeySequence::Paste)},
            {QStringLiteral("selectAll"), text(QKeySequence::SelectAll)}};
}

QPointF TextContextTarget::caretPosition() const {
    return m_editor->property("cursorRectangle").toRectF().bottomLeft();
}

bool TextContextTarget::popupHasFocus(QWindow *popup) const {
    return popup && m_editor && popup != m_editor->window() &&
           QGuiApplication::focusWindow() == popup;
}

bool TextContextTarget::restoreEditorFocus(QWindow *popup, bool commandSelected) {
    disconnect(m_focusRecovery);
    if (!m_editor || !m_editor->isVisible() || !m_editor->isEnabled())
        return false;
    auto *owner = m_editor->window();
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
    if (!commandSelected && focusedItem && focusedItem != m_editor &&
        !focusedItem->isAncestorOf(m_editor))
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
    m_editor->forceActiveFocus(Qt::PopupFocusReason);
    return true;
}

bool TextContextTarget::eventFilter(QObject *watched, QEvent *event) {
    if (!m_editor || !m_editor->isEnabled() || !m_editor->isVisible())
        return false;

    if (event->type() == QEvent::ContextMenu) {
        const auto *context = static_cast<const QContextMenuEvent *>(event);
        const bool keyboard = context->reason() == QContextMenuEvent::Keyboard;
        if (keyboard && !m_editor->hasActiveFocus())
            return false;
        // TextInput and TextEdit relocate the context event to the caret. Use the
        // original scene position for a pointer request, including over spin arrows.
        const auto position = keyboard ? caretPosition() : m_editor->mapFromScene(context->pos());
        event->accept();
        emit requested(position);
        return true;
    }

    if (watched == m_editor && (event->type() == QEvent::KeyPress ||
                                event->type() == QEvent::ShortcutOverride)) {
        const auto *key = static_cast<const QKeyEvent *>(event);
        if (key->key() == Qt::Key_Menu ||
            (key->key() == Qt::Key_F10 && key->modifiers() == Qt::ShiftModifier)) {
            event->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat())
                emit requested(caretPosition());
            return true;
        }
    }
    return false;
}
