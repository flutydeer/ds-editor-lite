#include "ApplicationMenuSpec.h"
#include "QuickIconSource.h"

#include <lite/GUI/Controls/Menu.h>
#include <QAction>
#include <QStyle>
#include <QStyleOptionMenuItem>
#include <algorithm>

QVariantMap applicationMenuSpec(Menu &menu) {
    menu.ensurePolished();
    const auto extent = menu.sizeHint();
    QVariantList rows;
    QRect occupied;
    for (auto *action : menu.actions()) {
        const auto option = menu.actionStyleOption(action);
        if (!action->isVisible() || option.rect.isEmpty())
            continue;
        const auto label = option.text.section(QLatin1Char('\t'), 0, 0);
        auto shortcut = option.text.section(QLatin1Char('\t'), 1);
        if (shortcut.isEmpty())
            shortcut = action->shortcut().toString(QKeySequence::NativeText);
        const int shortcutLeft = menu.shortcutTextLeft(option, shortcut) - option.rect.left();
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
            {"icon", quickIconSource(option.icon, {16, 16}, menu.devicePixelRatioF(),
                                     action->isEnabled() ? QIcon::Normal : QIcon::Disabled)},
            {"font", option.font},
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
        {"shortcutInk", menu.shortcutTextColor()},
        {"selectedShortcutInk", menu.shortcutSelectedTextColor()},
        {"mnemonics", bool(menu.style()->styleHint(QStyle::SH_UnderlineShortcut, nullptr, &menu))},
    };
}
