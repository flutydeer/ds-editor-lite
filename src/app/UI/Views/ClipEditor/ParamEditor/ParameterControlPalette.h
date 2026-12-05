#pragma once

#include <lite/GUI/Theme/ThemeManager.h>
#include <QVariantMap>

inline QVariantMap parameterControlPalette() {
    const auto *theme = ThemeManager::instance();
    QVariantMap colors;
    for (const auto *token : {"surface.panel",
                              "border.subtle",
                              "editor.canvas",
                              "surface.popup",
                              "text.primary",
                              "text.secondary",
                              "text.emphasis",
                              "icon.primary",
                              "icon.disabled",
                              "accent.default",
                              "selection.fill",
                              "selection.hoverFill",
                              "control.fill.default",
                              "control.fill.hover",
                              "control.fill.pressed",
                              "control.fill.checked",
                              "control.fill.checkedHover",
                              "control.fill.checkedPressed",
                              "control.border.default",
                              "control.foreground.default",
                              "control.foreground.pressed",
                              "control.foreground.checked",
                              "control.foreground.checkedPressed",
                              "speakerMix.emptyState.fill",
                              "speakerMix.emptyState.text"})
        colors.insert(QString::fromLatin1(token), theme->semanticColor(QString::fromLatin1(token)));
    return colors;
}
