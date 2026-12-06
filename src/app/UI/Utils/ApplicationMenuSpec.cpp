#include "ApplicationMenuSpec.h"
#include "QuickIconSource.h"
#include "QuickMenu.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/SystemUtils.h>
#include <QAction>
#include <QApplication>
#include <QFontMetrics>
#include <QStyle>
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

QVariantMap applicationMenuSpec(QuickMenu &menu, qreal dpr, const QFont &font) {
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
        QString label;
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
        const auto label = action->text().section(u'\t', 0, 0);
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
        const int rowHeight = action->isSeparator() ? 5 : qMax(iconHeight, lineHeight) + 10;
        measurements.append({action, children, label, shortcut, rowFont, labelWidth,
                             shortcutWidth, rowHeight});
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
