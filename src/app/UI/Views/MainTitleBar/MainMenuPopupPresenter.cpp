#include "MainMenuPopupPresenter.h"
#include "MainMenuView.h"
#include "TitleBarQuickView.h"
#include "UI/Utils/QuickIconSource.h"

#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <QAction>
#include <QApplication>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QStyle>
#include <QStyleOptionMenuItem>
#include <algorithm>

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
        auto *strip = m_bar.m_quickStrip->rootObject();
        auto *scene = strip->window();
        if (scene && scene != m_bar.m_quickStrip->quickWindow()) {
            const auto *widget = qobject_cast<QQuickWidget *>(focused);
            if (scene == m_bar.m_presentationWindow || (widget && widget->quickWindow() == scene))
                m_previousQuickFocus = scene->activeFocusItem();
        }
    }
    emit menu->aboutToShow();
    menu->ensurePolished();
    const auto extent = menu->sizeHint();
    QVariantList rows;
    QRect occupied;
    for (auto *action : menu->actions()) {
        const auto option = menu->actionStyleOption(action);
        if (!action->isVisible() || option.rect.isEmpty())
            continue;
        QString label = option.text.section(QLatin1Char('\t'), 0, 0);
        auto shortcut = option.text.section(QLatin1Char('\t'), 1);
        if (shortcut.isEmpty())
            shortcut = action->shortcut().toString(QKeySequence::NativeText);
        const int shortcutLeft = menu->shortcutTextLeft(option, shortcut) - option.rect.left();
        const int iconWidth = option.menuHasCheckableItems && option.icon.isNull()
                                  ? std::max(16, option.maxIconWidth)
                                  : option.maxIconWidth;
        rows.append(QVariantMap{
            {"command", QVariant::fromValue(action)},
            {"children", QVariant::fromValue(action->menu())},
            {"separator", action->isSeparator()},
            {"label", label},
            {"shortcut", shortcut},
            {"height", option.rect.height()},
            {"textInset", 12 + iconWidth},
            {"shortcutLeft", shortcutLeft},
            {"icon", quickIconSource(option.icon, {16, 16}, menu->devicePixelRatioF(),
             action->isEnabled() ? QIcon::Normal : QIcon::Disabled)},
            {"font", option.font}
        });
        occupied |= option.rect;
    }
    return {
        {"width", extent.width()},
        {"height", extent.height()},
        {"rows", rows},
        {"left", occupied.left()},
        {"top", occupied.top()},
        {"right", extent.width() - occupied.right() - 1},
        {"bottom", extent.height() - occupied.bottom() - 1},
        {"shortcutInk", menu->shortcutTextColor()},
        {"selectedShortcutInk", menu->shortcutSelectedTextColor()},
        {"mnemonics", bool(menu->style()->styleHint(QStyle::SH_UnderlineShortcut, nullptr, menu))}
    };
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
        const auto *strip = m_bar.m_quickStrip->rootObject();
        auto *surface = TitleBarQuickView::visualWindow(*target);
        if (!surface || target->window() != strip->window() || !target->isVisible() ||
            !target->isEnabled() || QApplication::activeModalWidget())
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
        QApplication::activeModalWidget())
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

bool MainMenuPopupPresenter::eventFilter(QObject *watched, QEvent *event) {
    // A native popup owns the pointer grab when it passes back over the menu bar.
    if (event->type() == QEvent::MouseMove && watched->isWindowType() &&
        m_bar.hoverQuickMenu(static_cast<QMouseEvent *>(event)->globalPosition()))
        return true;
    return QObject::eventFilter(watched, event);
}
