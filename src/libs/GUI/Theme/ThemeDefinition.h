#ifndef THEMEDEFINITION_H
#define THEMEDEFINITION_H

#include <QColor>
#include <QHash>
#include <QList>
#include <QString>

enum class ThemeColorType { Light, Dark, HighContrast };

inline QString themeColorTypeId(const ThemeColorType colorType) {
    switch (colorType) {
        case ThemeColorType::Light:
            return QStringLiteral("light");
        case ThemeColorType::HighContrast:
            return QStringLiteral("highContrast");
        case ThemeColorType::Dark:
            break;
    }
    return QStringLiteral("dark");
}

// One declared color variant inside a theme family.
struct ThemeVariantInfo {
    QString id;
    QString name;
    ThemeColorType colorType = ThemeColorType::Dark;

    friend bool operator==(const ThemeVariantInfo &, const ThemeVariantInfo &) = default;
};

// A theme family groups the appearance variants a user selects between.
struct ThemeFamilyInfo {
    QString id; // theme family ID = folder name on disk
    QString name;
    QString author;
    QList<ThemeVariantInfo> variants;

    friend bool operator==(const ThemeFamilyInfo &, const ThemeFamilyInfo &) = default;
};

// A fully loaded and resolved variant.
struct ThemeDefinition {
    QString familyId;
    QString variantId;
    QString name; // variant display name
    QString author;
    ThemeColorType colorType = ThemeColorType::Dark;

    QString styleSheet;                    // combined QSS from all styleSheets files
    QList<QColor> paletteColors;           // parsed app-color-palette.json
    QString lyricStyleSheet;               // content of lyricStyleSheet file
    QHash<QString, QColor> semanticColors; // resolved semantic tokens from colors.json
};

#endif // THEMEDEFINITION_H
