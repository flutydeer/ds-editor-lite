#include <lite/GUI/Theme/ThemeLoader.h>

#include <lite/GUI/Theme/ThemeColorResolver.h>
#include "ThemeColors.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

static QString s_lastError;

namespace {

    struct LocatedFamily {
        bool external = false;
        QString root;
    };

    QString bundledFamilyRoot(const QString &familyId) {
        return QStringLiteral(":/theme/%1").arg(familyId);
    }

    QString externalFamilyRoot(const QString &familyId) {
        const auto root = ThemeLoader::externalThemeRoot();
        if (root.isEmpty())
            return {};
        return QDir(root).filePath(familyId);
    }

    std::optional<LocatedFamily> locateFamily(const QString &familyId) {
        const auto externalRoot = externalFamilyRoot(familyId);
        if (!externalRoot.isEmpty() &&
            QFileInfo::exists(QDir(externalRoot).filePath(QStringLiteral("theme.json")))) {
            return LocatedFamily{.external = true, .root = externalRoot};
        }
        const auto bundledRoot = bundledFamilyRoot(familyId);
        if (QFileInfo::exists(QStringLiteral(":/theme/%1/theme.json").arg(familyId))) {
            return LocatedFamily{.external = false, .root = bundledRoot};
        }
        return std::nullopt;
    }

    bool isSafeId(const QString &id) {
        if (id.isEmpty() || QDir::isAbsolutePath(id))
            return false;
        const auto parts = id.split(QRegularExpression(QStringLiteral("[/\\\\]")));
        return parts.size() == 1 && parts.first() != QStringLiteral(".") &&
               parts.first() != QStringLiteral("..");
    }

    bool isSafeResourceName(const QString &fileName) {
        if (fileName.isEmpty() || QDir::isAbsolutePath(fileName))
            return false;
        const auto parts = fileName.split(QRegularExpression(QStringLiteral("[/\\\\]")));
        for (const auto &part : parts) {
            if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral(".."))
                return false;
        }
        return true;
    }

    bool readJsonObject(const QString &path, QJsonObject *object, QString *error) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            *error = QStringLiteral("Cannot open '%1'").arg(path);
            return false;
        }
        QJsonParseError parseError;
        const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            *error = QStringLiteral("Invalid JSON object '%1': %2")
                         .arg(path, parseError.errorString());
            return false;
        }
        *object = document.object();
        return true;
    }

    std::optional<ThemeColorType> parseColorType(const QString &value) {
        if (value == QStringLiteral("light"))
            return ThemeColorType::Light;
        if (value == QStringLiteral("dark"))
            return ThemeColorType::Dark;
        if (value == QStringLiteral("highContrast"))
            return ThemeColorType::HighContrast;
        return std::nullopt;
    }

    bool readVariantManifest(const QString &familyRoot, const QString &variantId,
                             ThemeVariantInfo *variant, QString *error) {
        const auto manifestPath =
            QDir(familyRoot).filePath(variantId + QStringLiteral("/manifest.json"));
        QJsonObject manifest;
        if (!readJsonObject(manifestPath, &manifest, error))
            return false;

        const auto name = manifest.value(QStringLiteral("name")).toString();
        const auto colorTypeValue = manifest.value(QStringLiteral("colorType")).toString();
        if (name.isEmpty() || colorTypeValue.isEmpty()) {
            *error = QStringLiteral("Manifest missing required fields (name, colorType): %1")
                         .arg(manifestPath);
            return false;
        }
        const auto colorType = parseColorType(colorTypeValue);
        if (!colorType) {
            *error = QStringLiteral("Invalid colorType '%1' in manifest: %2")
                         .arg(colorTypeValue, manifestPath);
            return false;
        }
        variant->id = variantId;
        variant->name = name;
        variant->colorType = *colorType;
        return true;
    }

    // Variant files live in the variant directory, but a family may keep shared
    // assets (for example stylesheets) in its root. The variant directory wins.
    QString resolveFamilyFile(const LocatedFamily &family, const QString &variantId,
                              const QString &fileName) {
        const auto variantPath = QDir(family.root)
                                     .filePath(variantId + QStringLiteral("/") + fileName);
        if (QFileInfo::exists(variantPath))
            return variantPath;
        const auto sharedPath = QDir(family.root).filePath(fileName);
        if (QFileInfo::exists(sharedPath))
            return sharedPath;
        return variantPath;
    }

}

QString ThemeLoader::lastError() {
    return s_lastError;
}

QString ThemeLoader::externalThemeRoot() {
    const auto value = qEnvironmentVariable("DS_EDITOR_THEME_DIR").trimmed();
    if (value.isEmpty())
        return {};

    const QFileInfo info(value);
    if (!info.exists() || !info.isDir())
        return {};
    return info.absoluteFilePath();
}

QStringList ThemeLoader::themeCandidates() {
    QStringList result;

    const auto externalRoot = externalThemeRoot();
    if (!externalRoot.isEmpty()) {
        const QDir externalThemeDir(externalRoot);
        for (const auto &subdir : externalThemeDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (QFileInfo::exists(
                    externalThemeDir.filePath(subdir + QStringLiteral("/theme.json"))) &&
                !result.contains(subdir))
                result.append(subdir);
        }
    }

    QDir themeDir(QStringLiteral(":/theme"));
    for (const auto &subdir : themeDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (QFileInfo::exists(
                QStringLiteral(":/theme/%1/theme.json").arg(subdir)) &&
            !result.contains(subdir))
            result.append(subdir);
    }
    return result;
}

std::optional<ThemeFamilyInfo> ThemeLoader::familyInfo(const QString &familyId) {
    s_lastError.clear();

    if (!isSafeId(familyId)) {
        s_lastError = QStringLiteral("Invalid theme family id: %1").arg(familyId);
        return std::nullopt;
    }

    const auto located = locateFamily(familyId);
    if (!located) {
        s_lastError = QStringLiteral("Theme family '%1' was not found").arg(familyId);
        return std::nullopt;
    }

    const auto manifestPath = QDir(located->root).filePath(QStringLiteral("theme.json"));
    QJsonObject root;
    if (!readJsonObject(manifestPath, &root, &s_lastError))
        return std::nullopt;

    const auto name = root.value(QStringLiteral("name")).toString();
    if (name.isEmpty()) {
        s_lastError = QStringLiteral("Theme manifest missing required field 'name': %1")
                          .arg(manifestPath);
        return std::nullopt;
    }

    const auto variantsValue = root.value(QStringLiteral("variants"));
    if (!variantsValue.isArray() || variantsValue.toArray().isEmpty()) {
        s_lastError = QStringLiteral("Theme manifest requires a non-empty 'variants' array: %1")
                          .arg(manifestPath);
        return std::nullopt;
    }

    ThemeFamilyInfo family;
    family.id = familyId;
    family.name = name;
    family.author = root.value(QStringLiteral("author")).toString();

    QSet<QString> variantIds;
    QSet<int> colorTypes;
    QString firstVariantError;
    for (const auto &value : variantsValue.toArray()) {
        const auto variantId = value.toString();
        if (!isSafeId(variantId)) {
            s_lastError = QStringLiteral("Invalid variant id '%1' in manifest: %2")
                              .arg(variantId, manifestPath);
            return std::nullopt;
        }
        if (variantIds.contains(variantId)) {
            s_lastError = QStringLiteral("Duplicate variant id '%1' in manifest: %2")
                              .arg(variantId, manifestPath);
            return std::nullopt;
        }
        variantIds.insert(variantId);

        ThemeVariantInfo variant;
        QString variantError;
        if (!readVariantManifest(located->root, variantId, &variant, &variantError)) {
            if (firstVariantError.isEmpty())
                firstVariantError = variantError;
            qWarning().noquote() << "Skipping invalid theme variant"
                                 << (familyId + QLatin1Char('/') + variantId) << ":"
                                 << variantError;
            continue;
        }

        const int colorType = static_cast<int>(variant.colorType);
        if (colorTypes.contains(colorType)) {
            s_lastError = QStringLiteral("Duplicate colorType '%1' in theme family '%2'")
                              .arg(themeColorTypeId(variant.colorType), familyId);
            return std::nullopt;
        }
        colorTypes.insert(colorType);
        family.variants.append(variant);
    }
    if (family.variants.isEmpty()) {
        s_lastError = firstVariantError.isEmpty()
                          ? QStringLiteral("Theme family '%1' has no valid variants").arg(familyId)
                          : firstVariantError;
        return std::nullopt;
    }
    s_lastError.clear();
    return family;
}

QList<ThemeFamilyInfo> ThemeLoader::themeFamilies() {
    QList<ThemeFamilyInfo> result;
    for (const auto &familyId : themeCandidates()) {
        auto family = familyInfo(familyId);
        if (family) {
            result.append(*family);
        } else {
            qWarning().noquote() << "Skipping invalid theme family" << familyId << ":"
                                 << s_lastError;
        }
    }
    return result;
}

std::optional<ThemeDefinition> ThemeLoader::load(const QString &familyId,
                                                  const QString &variantId) {
    s_lastError.clear();

    if (!isSafeId(familyId)) {
        s_lastError = QStringLiteral("Invalid theme family id: %1").arg(familyId);
        return std::nullopt;
    }
    if (!isSafeId(variantId)) {
        s_lastError = QStringLiteral("Invalid theme variant id: %1").arg(variantId);
        return std::nullopt;
    }

    const auto family = familyInfo(familyId);
    if (!family)
        return std::nullopt;

    const auto variantIt =
        std::find_if(family->variants.cbegin(), family->variants.cend(),
                     [&](const ThemeVariantInfo &variant) { return variant.id == variantId; });
    if (variantIt == family->variants.cend()) {
        s_lastError = QStringLiteral("Theme family '%1' has no variant '%2'")
                          .arg(familyId, variantId);
        return std::nullopt;
    }

    const auto located = locateFamily(familyId);
    if (!located) {
        s_lastError = QStringLiteral("Theme family '%1' was not found").arg(familyId);
        return std::nullopt;
    }

    const auto variantRoot = QDir(located->root).filePath(variantId);
    const auto manifestPath = QDir(variantRoot).filePath(QStringLiteral("manifest.json"));
    QJsonObject root;
    if (!readJsonObject(manifestPath, &root, &s_lastError))
        return std::nullopt;

    auto filePath = [&](const QString &fileName) {
        return resolveFamilyFile(*located, variantId, fileName);
    };

    // --- Load semantic color tokens ---
    const auto colorsFileName = root.value(QStringLiteral("colors")).toString();
    if (!isSafeResourceName(colorsFileName)) {
        s_lastError = QStringLiteral("Manifest missing required field 'colors': %1")
                          .arg(manifestPath);
        return std::nullopt;
    }

    QFile colorsFile(filePath(colorsFileName));
    if (!colorsFile.open(QIODevice::ReadOnly)) {
        s_lastError = QStringLiteral("Cannot open colors file '%1' for theme: %2/%3")
                          .arg(colorsFileName, familyId, variantId);
        return std::nullopt;
    }

    QString colorsError;
    const auto themeColors = ThemeColorResolver::parse(colorsFile.readAll(), &colorsError);
    colorsFile.close();
    if (!themeColors) {
        s_lastError = QStringLiteral("Invalid colors file '%1' for theme '%2/%3': %4")
                          .arg(colorsFileName, familyId, variantId, colorsError);
        return std::nullopt;
    }

    QStringList missingTokens;
    for (const char *tokenName : themeTokenNames) {
        if (!themeColors->tokens.contains(QString::fromLatin1(tokenName)))
            missingTokens.append(QString::fromLatin1(tokenName));
    }
    if (!missingTokens.isEmpty()) {
        s_lastError = QStringLiteral("Theme '%1/%2' is missing required tokens: %3")
                          .arg(familyId, variantId, missingTokens.join(QStringLiteral(", ")));
        return std::nullopt;
    }

    // --- Load style sheets ---
    const auto styleSheets = root.value(QStringLiteral("styleSheets")).toArray();
    QString combinedStyleSheet;
    for (const auto &val : styleSheets) {
        const auto fileName = val.toString();
        if (fileName.isEmpty()) {
            s_lastError = QStringLiteral("Empty file name in styleSheets list for theme: %1/%2")
                              .arg(familyId, variantId);
            return std::nullopt;
        }
        if (!isSafeResourceName(fileName)) {
            s_lastError = QStringLiteral("Invalid QSS file name '%1' for theme: %2/%3")
                              .arg(fileName, familyId, variantId);
            return std::nullopt;
        }

        QFile file(filePath(fileName));
        if (!file.open(QIODevice::ReadOnly)) {
            s_lastError = QStringLiteral("Cannot open QSS file '%1' for theme: %2/%3")
                              .arg(fileName, familyId, variantId);
            return std::nullopt;
        }

        const QString rawStyleSheet = QString::fromUtf8(file.readAll());
        file.close();

        QString substitutionError;
        const auto resolvedStyleSheet = ThemeColorResolver::applyToStyleSheet(
            rawStyleSheet, *themeColors, nullptr, &substitutionError);
        if (!resolvedStyleSheet) {
            s_lastError =
                QStringLiteral("Invalid color placeholder in QSS file '%1' for theme '%2/%3': %4")
                    .arg(fileName, familyId, variantId, substitutionError);
            return std::nullopt;
        }
        combinedStyleSheet += *resolvedStyleSheet + QLatin1Char('\n');
    }

    if (combinedStyleSheet.isEmpty()) {
        s_lastError =
            QStringLiteral("No style sheets loaded or all empty for theme: %1/%2")
                .arg(familyId, variantId);
        return std::nullopt;
    }

    // --- Load appColorPalette ---
    const auto paletteFileName = root.value(QStringLiteral("appColorPalette")).toString();
    QList<QColor> paletteColors;
    if (!paletteFileName.isEmpty()) {
        if (!isSafeResourceName(paletteFileName)) {
            s_lastError = QStringLiteral("Invalid palette file name '%1' for theme: %2/%3")
                              .arg(paletteFileName, familyId, variantId);
            return std::nullopt;
        }

        QFile paletteFile(filePath(paletteFileName));
        if (!paletteFile.open(QIODevice::ReadOnly)) {
            s_lastError = QStringLiteral("Cannot open palette file '%1' for theme: %2/%3")
                              .arg(paletteFileName, familyId, variantId);
            return std::nullopt;
        }

        const auto paletteDoc = QJsonDocument::fromJson(paletteFile.readAll());
        paletteFile.close();
        if (!paletteDoc.isObject()) {
            s_lastError = QStringLiteral("Palette file is not a valid JSON object: %1")
                              .arg(filePath(paletteFileName));
            return std::nullopt;
        }

        const auto arr = paletteDoc.object().value(QStringLiteral("baseColors")).toArray();
        for (const auto &val : arr) {
            QColor c(val.toString());
            if (!c.isValid()) {
                s_lastError =
                    QStringLiteral("Invalid color value '%1' in palette for theme: %2/%3")
                        .arg(val.toString(), familyId, variantId);
                return std::nullopt;
            }
            paletteColors.append(c);
        }
    }

    if (paletteColors.isEmpty()) {
        s_lastError = QStringLiteral("Missing or incomplete appColorPalette in theme: %1/%2")
                          .arg(familyId, variantId);
        return std::nullopt;
    }

    // --- Load lyricStyleSheet ---
    const auto lyricFileName = root.value(QStringLiteral("lyricStyleSheet")).toString();
    QString lyricStyleSheet;
    if (!lyricFileName.isEmpty()) {
        if (!isSafeResourceName(lyricFileName)) {
            s_lastError =
                QStringLiteral("Invalid lyric style sheet name '%1' for theme: %2/%3")
                    .arg(lyricFileName, familyId, variantId);
            return std::nullopt;
        }

        QFile lyricFile(filePath(lyricFileName));
        if (!lyricFile.open(QIODevice::ReadOnly)) {
            s_lastError =
                QStringLiteral("Cannot open lyric style sheet '%1' for theme: %2/%3")
                    .arg(lyricFileName, familyId, variantId);
            return std::nullopt;
        }

        const QString rawLyricStyleSheet = QString::fromUtf8(lyricFile.readAll());
        lyricFile.close();

        QString substitutionError;
        const auto resolvedLyricStyleSheet = ThemeColorResolver::applyToStyleSheet(
            rawLyricStyleSheet, *themeColors, nullptr, &substitutionError);
        if (!resolvedLyricStyleSheet) {
            s_lastError = QStringLiteral(
                              "Invalid color placeholder in lyric QSS file '%1' for theme "
                              "'%2/%3': %4")
                              .arg(lyricFileName, familyId, variantId, substitutionError);
            return std::nullopt;
        }
        lyricStyleSheet = *resolvedLyricStyleSheet;
    }

    if (lyricStyleSheet.isEmpty()) {
        s_lastError = QStringLiteral("Missing or empty lyricStyleSheet in theme: %1/%2")
                          .arg(familyId, variantId);
        return std::nullopt;
    }

    // --- All-or-nothing: construct result ---
    ThemeDefinition def;
    def.familyId = familyId;
    def.variantId = variantId;
    def.name = variantIt->name;
    def.author = family->author;
    def.colorType = variantIt->colorType;
    def.styleSheet = combinedStyleSheet;
    def.paletteColors = paletteColors;
    def.lyricStyleSheet = lyricStyleSheet;
    def.semanticColors = themeColors->tokens;
    return def;
}

bool ThemeLoader::isSafeResourceName(const QString &fileName) {
    return ::isSafeResourceName(fileName);
}

bool ThemeLoader::isSafeId(const QString &id) {
    return ::isSafeId(id);
}
