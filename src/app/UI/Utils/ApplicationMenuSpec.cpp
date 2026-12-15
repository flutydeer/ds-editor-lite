#include "ApplicationMenuSpec.h"
#include "QuickIconSource.h"
#include "QuickMenu.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QAction>
#include "UI/Quick/ControlStyle.h"
#include "UI/Quick/PopupWindowStyle.h"
#include <QFontMetrics>
#include <utility>

namespace {
    QList<QAction *> visibleMenuRows(const QuickMenu &menu) {
        QList<QAction *> rows;
        QAction *separator = nullptr;
        for (auto *action : menu.actions()) {
            if (!action->isVisible())
                continue;
            if (action->isSeparator()) {
                if (!rows.isEmpty() && !separator)
                    separator = action;
                continue;
            }
            if (separator)
                rows.append(std::exchange(separator, nullptr));
            rows.append(action);
        }
        return rows;
    }
}

ApplicationMenuSpec applicationMenuSpec(QuickMenu &menu, qreal dpr, const QFont &font) {
    constexpr int iconExtent = 16;
    constexpr int iconSpacing = 4;
    constexpr int labelPadding = 12;
    constexpr int rightPadding = 6;
    constexpr int arrowPadding = 36;
    constexpr int shortcutGap = 12;
    constexpr int minimumContentWidth = 96;
    struct Row {
        QAction *command;
        QuickMenu *children;
        QString shortcut;
        QFont font;
        int labelWidth;
        int shortcutWidth;
        int height;
    };
    QList<Row> measurements;
    const QFontMetrics menuMetrics(font);
    bool hasIcons = false;
    bool hasCheckMarks = false;
    bool hasChildren = false;
    int shortcutColumn = 0;
    int height = 0;
    for (auto *action : visibleMenuRows(menu)) {
        auto *children = QuickMenu::fromAction(action);
        const auto label = ApplicationMenuRow::labelFor(action->text());
        auto shortcut = action->text().section(u'\t', 1);
        if (shortcut.isEmpty())
            shortcut = action->shortcut().toString(QKeySequence::NativeText);
        const auto rowFont = action->font().resolve(font);
        const QFontMetrics metrics(rowFont);
        const int labelWidth =
            metrics.boundingRect(QRect(), Qt::TextSingleLine | Qt::TextShowMnemonic, label).width();
        const int shortcutWidth = metrics.horizontalAdvance(shortcut);
        const int lineHeight = qMax(menuMetrics.height(), metrics.height());
        const int iconHeight = action->icon().isNull() ? 0 : iconExtent;
        const int rowHeight = action->isSeparator()
                                  ? ControlStyle::menuSeparatorHeight()
                                  : ControlStyle::menuRowHeight(lineHeight, iconHeight);
        measurements.append({action, children, shortcut, rowFont, labelWidth, shortcutWidth,
                             rowHeight});
        hasIcons = hasIcons || !action->icon().isNull();
        hasCheckMarks = hasCheckMarks || action->isCheckable();
        hasChildren = hasChildren || children;
        shortcutColumn =
            qMax(shortcutColumn, qMax(shortcutWidth, menuMetrics.horizontalAdvance(shortcut)));
        height += rowHeight;
    }
    const int iconColumn = hasIcons ? iconExtent + iconSpacing : 0;
    const int textInset = labelPadding + qMax(iconColumn, hasCheckMarks ? iconExtent : 0);
    const int trailing = hasChildren && shortcutColumn == 0 ? arrowPadding : rightPadding;
    int rowWidth = 0;
    for (const auto &row : measurements) {
        if (row.command->isSeparator())
            continue;
        const bool displaysIcon = row.command->isIconVisibleInMenu() && !row.command->icon().isNull();
        const int indicator = displaysIcon || hasCheckMarks
                                  ? qMax(iconColumn, iconExtent) + iconSpacing : iconColumn;
        const int gap = row.shortcut.isEmpty() ? 0 : shortcutGap;
        // Only rows with shortcuts contribute the gap; the shortcut column is shared.
        const int end = row.children && gap ? qMax(trailing, arrowPadding) : trailing;
        rowWidth = qMax(rowWidth, labelPadding + end +
                                     qMax(minimumContentWidth, indicator + row.labelWidth + gap));
    }
    rowWidth += shortcutColumn;
    const int edge = PopupWindowStyle::menuPadding(
        ThemeManager::instance()->semanticColor(ThemeToken::SurfacePopup));
    ApplicationMenuSpec spec{
        .width = rowWidth + 2 * edge,
        .height = height + 2 * edge,
        .inset = edge,
        .mnemonics = ControlStyle::showMnemonics()};
    spec.rows.reserve(measurements.size());
    for (const auto &row : measurements) {
        const auto icon = row.command->isIconVisibleInMenu() ? row.command->icon() : QIcon();
        const int shortcutEnd = row.children ? qMax(arrowPadding, trailing) : trailing;
        const auto mode = row.command->isEnabled() ? QIcon::Normal : QIcon::Disabled;
        spec.rows.append(ApplicationMenuRow{
            .command = row.command,
            .children = row.children,
            .separator = row.command->isSeparator(),
            .shortcut = row.shortcut,
            .height = row.height,
            .textInset = textInset,
            .shortcutLeft = rowWidth - shortcutEnd - row.shortcutWidth,
            .icon = quickIconSource(icon, {iconExtent, iconExtent}, dpr, mode),
            .font = row.font});
    }
    return spec;
}
