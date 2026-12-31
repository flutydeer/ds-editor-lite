#ifndef THEMEIDS_H
#define THEMEIDS_H

#include <QString>

// Theme-system vocabulary shared by ThemeManager, the appearance settings page
// and the automation adapter. Persisted setting values are owned by the app's
// AppearanceOption, which validates them as opaque strings.
namespace ThemeIds {
    inline QString defaultThemeId() {
        return QStringLiteral("lite");
    }

    inline QString systemModeId() {
        return QStringLiteral("system");
    }

    inline QString lightModeId() {
        return QStringLiteral("light");
    }

    inline QString darkModeId() {
        return QStringLiteral("dark");
    }

    inline QString defaultThemeMode() {
        return systemModeId();
    }

    inline bool isThemeModeId(const QString &mode) {
        return mode == systemModeId() || mode == lightModeId() || mode == darkModeId();
    }

    inline QString normalizedThemeModeId(const QString &mode) {
        const auto trimmed = mode.trimmed();
        return isThemeModeId(trimmed) ? trimmed : defaultThemeMode();
    }
}

#endif // THEMEIDS_H
