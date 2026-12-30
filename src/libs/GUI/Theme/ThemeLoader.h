#ifndef THEMELOADER_H
#define THEMELOADER_H

#include <lite/GUI/Theme/ThemeDefinition.h>

#include <optional>
#include <QList>
#include <QStringList>

class ThemeLoader {
public:
    /// Returns the external theme root from DS_EDITOR_THEME_DIR, if configured and present.
    static QString externalThemeRoot();

    /// Scan the external and bundled theme roots and return family IDs that
    /// contain a theme.json manifest.
    static QStringList themeCandidates();

    /// Parse a family manifest and the manifests of its declared variants.
    /// Returns nullopt if the family manifest or any referenced variant manifest
    /// is invalid.
    static std::optional<ThemeFamilyInfo> familyInfo(const QString &familyId);

    /// Load every valid theme family. Invalid families are skipped and reported
    /// through lastError().
    static QList<ThemeFamilyInfo> themeFamilies();

    /// Load one variant by family ID and variant ID. Returns nullopt if any file
    /// is missing or fails validation, guaranteeing all-or-nothing semantics.
    static std::optional<ThemeDefinition> load(const QString &familyId, const QString &variantId);

    /// Returns a human-readable error message from the last failed load() call.
    static QString lastError();

private:
    static bool isSafeResourceName(const QString &fileName);
    static bool isSafeId(const QString &id);
};

#endif // THEMELOADER_H
