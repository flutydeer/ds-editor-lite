#include "MainMenuPopupPresenter.h"
#include "MainMenuView.h"

#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <QAction>
#include <QBuffer>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStyle>
#include <QStyleOptionMenuItem>
#include <algorithm>

namespace {
    QString iconSource(const QIcon &icon, bool enabled, qreal scale) {
        if (icon.isNull())
            return {};
        const auto pixmap = icon.pixmap({16, 16}, scale, enabled ? QIcon::Normal : QIcon::Disabled);
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        if (!pixmap.save(&buffer, "PNG"))
            return {};
        return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
    }
}

MainMenuPopupPresenter::MainMenuPopupPresenter(MainMenuView &bar) : QObject(&bar), m_bar(bar) {
}

QVariantMap MainMenuPopupPresenter::prepare(QObject *source) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    auto *menu = qobject_cast<Menu *>(source);
    if (!menu)
        return {};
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
            {"icon", iconSource(option.icon, action->isEnabled(), menu->devicePixelRatioF())},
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

void MainMenuPopupPresenter::dismissed(QObject *source, QQuickItem *content) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    if (auto *menu = qobject_cast<QMenu *>(source);
        menu && m_open.value(menu) == content && m_open.remove(menu))
        emit menu->aboutToHide();
    if (m_open.isEmpty())
        qGuiApp->removeEventFilter(this);
}

void MainMenuPopupPresenter::trigger(QObject *object) {
    const QPointer<QAction> action = qobject_cast<QAction *>(object);
    if (action)
        QMetaObject::invokeMethod(
            this,
            [this, action] {
                const SingletonRegistry::Scope scope(ObjectContext::of(this));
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
