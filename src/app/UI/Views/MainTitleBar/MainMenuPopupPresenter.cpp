#include "MainMenuPopupPresenter.h"
#include "MainMenuView.h"
#include "TitleBarQuickView.h"
#include "UI/Utils/ApplicationMenuSpec.h"

#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/Support/ObjectContext.h>
#include <QAction>
#include <QApplication>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>

MainMenuPopupPresenter::MainMenuPopupPresenter(MainMenuView &bar) : QObject(&bar), m_bar(bar) {
}

QVariantMap MainMenuPopupPresenter::prepare(QObject *source) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    auto *menu = qobject_cast<Menu *>(source);
    if (!menu)
        return {};
    if (m_open.isEmpty()) {
        m_previousFocus.clear();
        m_previousQuickFocus.clear();
        auto *focused = m_bar.window()->focusWidget();
        if (focused && focused != &m_bar && !m_bar.isAncestorOf(focused))
            m_previousFocus = focused;
        auto *scene = m_bar.quickStrip() ? m_bar.quickStrip()->window() : nullptr;
        const auto *widget = qobject_cast<QQuickWidget *>(focused);
        if (scene && (scene == m_bar.m_presentationWindow ||
                      (widget && widget->quickWindow() == scene)))
            m_previousQuickFocus = scene->activeFocusItem();
    }
    emit menu->aboutToShow();
    return applicationMenuSpec(*menu);
}

void MainMenuPopupPresenter::prepareOpaqueSurface(QQuickItem *content, const QColor &color) {
    auto *window = content ? content->window() : nullptr;
    if (!window || window->type() != Qt::Popup || window->handle() || color.alpha() != 255)
        return;
    // Let the compositor apply its rounded outline once to a solid menu surface.
    window->setColor(color);
    auto format = window->format();
    format.setAlphaBufferSize(0);
    window->setFormat(format);
}

void MainMenuPopupPresenter::presented(QObject *source, QQuickItem *content) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    if (auto *menu = qobject_cast<QMenu *>(source); menu && content) {
        if (m_open.isEmpty())
            qGuiApp->installEventFilter(this);
        m_open.insert(menu, content);
        if (auto *window = content->window()) {
            ObjectContext::bind(window);
            if (window->flags().testFlag(Qt::Popup))
                WindowFrameUtils::applyPopupEffects(*window);
        }
    }
}

void MainMenuPopupPresenter::dismissed(QObject *source, QQuickItem *content, bool closing) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    if (auto *menu = qobject_cast<QMenu *>(source);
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
    auto *active = QGuiApplication::focusWindow();
    if (m_previousQuickFocus) {
        const auto target = m_previousQuickFocus;
        m_previousQuickFocus.clear();
        const auto *strip = m_bar.quickStrip();
        auto *surface = TitleBarQuickView::visualWindow(*target);
        if (!surface || !strip || target->window() != strip->window() || !target->isVisible() ||
            !target->isEnabled() || WindowDialogs::blocks(*surface))
            return;
        if (active && active != surface && (active->type() != Qt::Popup || active->isVisible()))
            return;
        if (QGuiApplication::applicationState() == Qt::ApplicationActive)
            surface->requestActivate();
        if (auto *widget = m_previousFocus.data();
            widget && widget->isVisible() && widget->window()->windowHandle() == surface)
            widget->setFocus(Qt::PopupFocusReason);
        m_previousFocus.clear();
        target->forceActiveFocus(Qt::PopupFocusReason);
        return;
    }
    if (!m_previousFocus)
        return;
    const auto target = m_previousFocus;
    auto *owner = m_bar.window();
    auto *surface = owner->windowHandle();
    if (!surface || target->window() != owner || !target->isVisible() || !target->isEnabled() ||
        WindowDialogs::blocks(*surface))
        return;
    if (active && active != surface && (active->type() != Qt::Popup || active->isVisible()))
        return;
    m_previousFocus.clear();
    if (auto *focused = QApplication::focusWidget();
        focused && focused != target && focused != &m_bar && !m_bar.isAncestorOf(focused))
        return;
    // Native focus changes from the closing popup may still be queued.
    if (QGuiApplication::applicationState() == Qt::ApplicationActive)
        surface->requestActivate();
    target->setFocus(Qt::PopupFocusReason);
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

QQuickItem *MainMenuPopupPresenter::contentFor(const QMenu *source) const {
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
    // A native popup owns the pointer grab when it passes back over the menu bar.
    if (event->type() == QEvent::MouseMove && watched->isWindowType() &&
        m_bar.hoverQuickMenu(static_cast<QMouseEvent *>(event)->globalPosition()))
        return true;
    return QObject::eventFilter(watched, event);
}
