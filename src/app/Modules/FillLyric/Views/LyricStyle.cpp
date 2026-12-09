#include "LyricStyle.h"
#include <lite/GUI/Theme/ThemeManager.h>

namespace FillLyric {
    QVariantMap lyricControlColors() {
        QVariantMap colors;
        const auto *theme = ThemeManager::instance();
        for (const auto token : {"border.default",
                                 "border.subtle",
                                 "status.info",
                                 "status.error",
                                 "surface.window",
                                 "surface.panel",
                                 "surface.input",
                                 "surface.popup",
                                 "surface.sunken",
                                 "tooltip.background",
                                 "tooltip.border",
                                 "tooltip.text",
                                 "text.primary",
                                 "text.secondary",
                                 "text.accent",
                                 "accent.default",
                                 "accent.subtle",
                                 "control.fill.default",
                                 "control.fill.disabled",
                                 "control.fill.hover",
                                 "control.fill.pressed",
                                 "control.border.default",
                                 "control.border.disabled",
                                 "control.border.focus",
                                 "control.foreground.default",
                                 "control.foreground.disabled",
                                 "control.foreground.pressed",
                                 "selection.fill",
                                 "selection.text",
                                 "selection.textFill",
                                 "border.strong",
                                 "scrollbar.handle",
                                 "scrollbar.handleHover",
                                 "scrollbar.handlePressed",
                                 "checkBox.fill.unchecked",
                                 "checkBox.fill.uncheckedHover",
                                 "checkBox.fill.uncheckedPressed",
                                 "control.fill.checked",
                                 "control.fill.checkedDisabled",
                                 "control.fill.checkedHover",
                                 "control.fill.checkedPressed",
                                 "text.onAccent",
                                 "icon.primary"})
            colors.insert(QString::fromLatin1(token),
                          theme->semanticColor(QString::fromLatin1(token)));
        return colors;
    }
}
