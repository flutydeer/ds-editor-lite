#include "ApplicationMenuSpec.h"
#include "QuickIconSource.h"
#include "QuickMenu.h"

#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/SystemUtils.h>
#include <QAction>
#include <QApplication>
#include <QFontMetrics>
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

QVariantMap applicationMenuSpec(QuickMenu &menu, qreal dpr, const QFont &font) {
    constexpr int iconExtent = 16;
    constexpr int labelPadding = 12;
    constexpr int rightPadding = 6;
    constexpr int arrowPadding = 36;
    constexpr int shortcutGap = 16;
    struct Row {
        QAction *command;
        QuickMenu *children;
        QString label;
        QString shortcut;
        QFont font;
        int labelWidth;
        int shortcutWidth;
        int height;
    };
    QList<Row> measurements;
    bool hasIcons = false;
    bool hasChildren = false;
    int shortcutColumn = 0;
    int height = 0;
    for (auto *action : menu.actions()) {
        if (!action->isVisible())
            continue;
        auto *children = QuickMenu::fromAction(action);
        const auto label = action->text().section(u'\t', 0, 0);
        auto shortcut = action->text().section(u'\t', 1);
        if (shortcut.isEmpty())
            shortcut = action->shortcut().toString(QKeySequence::NativeText);
        const auto rowFont = action->font().resolve(font);
        const QFontMetrics metrics(rowFont);
        const int labelWidth = metrics.size(Qt::TextShowMnemonic, label).width();
        const int shortcutWidth = metrics.horizontalAdvance(shortcut);
        const int rowHeight = action->isSeparator() ? 5 : qMax(iconExtent, metrics.height()) + 10;
        measurements.append({action, children, label, shortcut, rowFont, labelWidth,
                             shortcutWidth, rowHeight});
        hasIcons = hasIcons || action->isCheckable() || !action->icon().isNull();
        hasChildren = hasChildren || children;
        shortcutColumn = qMax(shortcutColumn, shortcutWidth);
        height += rowHeight;
    }
    const int textInset = labelPadding + (hasIcons ? iconExtent : 0);
    const int trailing = hasChildren && shortcutColumn == 0 ? arrowPadding : rightPadding;
    int rowWidth = 0;
    for (const auto &row : measurements) {
        const int shortcutSpace = shortcutColumn == 0 ? 0 : shortcutGap + shortcutColumn;
        const int end = row.children ? qMax(arrowPadding, trailing + shortcutSpace)
                                     : trailing + shortcutSpace;
        if (!row.command->isSeparator())
            rowWidth = qMax(rowWidth, textInset + row.labelWidth + end);
    }
    bool nativeFrame = false;
#ifdef Q_OS_WIN
    nativeFrame = SystemUtils::isWindows11() &&
                  QGuiApplication::platformName() == QStringLiteral("windows");
#endif
    const int edge = nativeFrame ? 6 : 7;
    QVariantList rows;
    for (const auto &row : measurements) {
        const auto icon = row.command->isIconVisibleInMenu() ? row.command->icon() : QIcon();
        const int shortcutEnd = row.children ? qMax(arrowPadding, trailing) : trailing;
        rows.append(QVariantMap{
            {"command", QVariant::fromValue(row.command)},
            {"children", QVariant::fromValue(row.children)},
            {"separator", row.command->isSeparator()},
            {"label", row.label},
            {"shortcut", row.shortcut},
            {"height", row.height},
            {"textInset", textInset},
            {"shortcutLeft", rowWidth - shortcutEnd - row.shortcutWidth},
            {"icon", quickIconSource(icon, {iconExtent, iconExtent}, dpr,
                                     row.command->isEnabled() ? QIcon::Normal : QIcon::Disabled)},
            {"font", row.font},
        });
    }
    const auto *theme = ThemeManager::instance();
    return {
        {"width", rowWidth + 2 * edge},
        {"height", height + 2 * edge},
        {"rows", rows},
        {"left", edge},
        {"top", edge},
        {"right", edge},
        {"bottom", edge},
        {"shortcutInk", theme->semanticColor(QStringLiteral("text.secondary"))},
        {"selectedShortcutInk", theme->semanticColor(QStringLiteral("text.primary"))},
        {"mnemonics", bool(QApplication::style()->styleHint(QStyle::SH_UnderlineShortcut))},
    };
}
