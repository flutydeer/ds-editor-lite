#include "MainMenuPopupPresenter.h"
#include "MainMenuView.h"
#include "MainTitleBar.h"
#include "UI/Utils/ApplicationMenuSpec.h"
#include "UI/Utils/QuickMenu.h"
#include "UI/Window/EditorWorkspaceHost.h"

#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/Support/ObjectContext.h>
#include <QAction>
#include <QCursor>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <utility>

MainMenuPopupPresenter::MainMenuPopupPresenter(MainMenuView &bar) : QObject(&bar), m_bar(bar) {
}

bool MainMenuPopupPresenter::request(int index, bool keyboard, bool hover) {
    const auto *strip = m_bar.quickStrip();
    if (!strip || !strip->isVisible() || !strip->isEnabled() ||
        index < 0 || index >= m_bar.m_quickActions.size())
        return false;
    if (auto *window = m_bar.commandWindow()) {
        if (auto *blocker = WindowDialogs::blockingWindow(*window); blocker && !ownsPopup(blocker))
            return false;
    }
    auto *action = m_bar.m_quickActions.at(index);
    auto *menu = QuickMenu::fromAction(action);
    if (!menu || !action->isEnabled() || !action->isVisible() ||
        (hover && (m_open.isEmpty() || m_open.contains(menu))))
        return false;
    setKeyboardNavigation(keyboard);
    emit menuRequested(index, menu);
    return true;
}

void MainMenuPopupPresenter::setKeyboardNavigation(bool keyboard) {
    const bool changed = keyboard != keyboardNavigation();
    if (keyboard)
        m_keyboardCursor = QCursor::pos();
    else
        m_keyboardCursor.reset();
    if (changed)
        emit keyboardNavigationChanged();
}

ApplicationMenuSpec MainMenuPopupPresenter::prepare(QObject *source) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    auto *menu = qobject_cast<QuickMenu *>(source);
    if (!menu)
        return {};
    if (!m_hasFocusSnapshot) {
        m_hasFocusSnapshot = true;
        m_previousQuickFocus.clear();
        auto *scene = m_bar.quickStrip() ? m_bar.quickStrip()->window() : nullptr;
        if (scene)
            m_previousQuickFocus = scene->activeFocusItem();
    }
    emit menu->aboutToShow();
    const auto *window = m_bar.commandWindow();
    return applicationMenuSpec(*menu, window ? window->devicePixelRatio() : 1, m_bar.font());
}

void MainMenuPopupPresenter::presented(QObject *source, QQuickItem *content) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    if (auto *menu = qobject_cast<QuickMenu *>(source); menu && content) {
        if (m_open.isEmpty())
            qGuiApp->installEventFilter(this);
        m_open.insert(menu, content);
        if (auto *window = content->window())
            ObjectContext::bind(window);
    }
}

void MainMenuPopupPresenter::dismissed(QObject *source, QQuickItem *content, bool closing) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    if (auto *menu = qobject_cast<QuickMenu *>(source);
        menu && m_open.value(menu) == content && m_open.remove(menu))
        emit menu->aboutToHide();
    if (m_open.isEmpty()) {
        qGuiApp->removeEventFilter(this);
        if (closing)
            QMetaObject::invokeMethod(this, &MainMenuPopupPresenter::restoreEditorFocus,
                                      Qt::QueuedConnection);
    }
}

void MainMenuPopupPresenter::restoreEditorFocus() {
    if (!m_open.isEmpty())
        return;
    const auto target = m_previousQuickFocus;
    m_previousQuickFocus.clear();
    m_hasFocusSnapshot = false;
    auto *surface = m_bar.commandWindow();
    const auto *strip = m_bar.quickStrip();
    const auto *active = QGuiApplication::focusWindow();
    if (!surface || !strip || !target || target->window() != strip->window() ||
        !target->isVisible() || !target->isEnabled() || WindowDialogs::blocks(*surface))
        return;
    if (active && active != surface && (active->type() != Qt::Popup || active->isVisible()))
        return;
    // Native focus changes from the closing popup may still be queued.
    if (QGuiApplication::applicationState() == Qt::ApplicationActive)
        surface->requestActivate();
    target->forceActiveFocus(Qt::PopupFocusReason);
}

void MainMenuPopupPresenter::trigger(QObject *object) {
    const QPointer<QAction> action = qobject_cast<QAction *>(object);
    if (action)
        QMetaObject::invokeMethod(
            this,
            [this, action] {
                const SingletonRegistry::Scope scope(ObjectContext::of(this));
                restoreEditorFocus();
                if (action && action->isVisible() && action->isEnabled())
                    action->trigger();
            },
            Qt::QueuedConnection);
}

QQuickItem *MainMenuPopupPresenter::contentFor(const QuickMenu *source) const {
    return m_open.value(source);
}

bool MainMenuPopupPresenter::ownsPopup(const QWindow *window) const {
    for (const auto &item : m_open) {
        if (item && item->window() == window)
            return true;
    }
    return false;
}

bool MainMenuPopupPresenter::eventFilter(QObject *watched, QEvent *event) {
    const auto type = event->type();
    if (type != QEvent::MouseMove && type != QEvent::MouseButtonPress && type != QEvent::TouchBegin)
        return false;
    auto *window = qobject_cast<QWindow *>(watched);
    if (!window)
        return false;
    if (type == QEvent::MouseButtonPress &&
        static_cast<QMouseEvent *>(event)->button() != Qt::LeftButton)
        return false;
    const auto position = static_cast<QPointerEvent *>(event)->point(0).globalPosition();
    // Exposing a popup can send a move at the stationary cursor over a different row.
    if (m_keyboardCursor) {
        if (type == QEvent::MouseMove && position.toPoint() == *m_keyboardCursor)
            return false;
        setKeyboardNavigation(false);
    }
    for (const auto &item : std::as_const(m_open)) {
        if (item && item->contains(item->mapFromGlobal(position)))
            return false;
    }
    const bool pressed = type != QEvent::MouseMove;
    auto *owner = m_bar.commandWindow();
    auto *underPointer = QGuiApplication::topLevelAt(position.toPoint());
    if (pressed && underPointer && underPointer != owner && !ownsPopup(underPointer)) {
        auto *workspace = qobject_cast<EditorWorkspaceHost *>(underPointer);
        auto *other = workspace && workspace->titleBar() ? workspace->titleBar()->menuView() : nullptr;
        if (!other || other->commandWindow() != underPointer || !other->isInWindowMenu() ||
            WindowDialogs::blocks(*underPointer))
            return false;
        auto *strip = other->quickStrip();
        if (!strip || !other->actionAt(strip->mapFromGlobal(position).toPoint()))
            return false;
        // The native grab still delivers this press to the first document.
        m_previousQuickFocus.clear();
        m_hasFocusSnapshot = false;
        emit dismissRequested();
        underPointer->raise();
        underPointer->requestActivate();
        other->handleMenuBarPointer(position, true);
    } else if ((window != owner && !ownsPopup(window)) ||
               !m_bar.handleMenuBarPointer(position, pressed)) {
        return false;
    }
    event->accept();
    return true;
}
