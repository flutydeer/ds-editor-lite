#include "tst_gui_components.h"

#include "Model/AppOptions/Options/AppearanceOption.h"
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeColorResolver.h>
#include <lite/GUI/Theme/ThemeLoader.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>

#include <QGuiApplication>
#include <QtTest/QTest>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSignalBlocker>
#include <QStyleHints>
#include <qpa/qplatformtheme.h>
#include <qpa/qwindowsysteminterface.h>
#include <private/qguiapplication_p.h>

namespace {

    class ControlledPlatformTheme final : public QPlatformTheme {
    public:
        Qt::ColorScheme colorScheme() const override {
            return requested == Qt::ColorScheme::Unknown ? systemScheme : requested;
        }

        void requestColorScheme(Qt::ColorScheme scheme) override {
            requested = scheme;
            publish();
        }

        void changeSystemScheme(Qt::ColorScheme scheme) {
            systemScheme = scheme;
            publish();
        }

    private:
        void publish() {
            // Use the same notification entry point as Qt's platform themes.
            QWindowSystemInterface::handleThemeChange<
                QWindowSystemInterface::SynchronousDelivery>();
        }

        Qt::ColorScheme requested = Qt::ColorScheme::Unknown;
        Qt::ColorScheme systemScheme = Qt::ColorScheme::Dark;
    };

    std::optional<ThemeColorTable> parse(const QByteArray &json, QString &error) {
        return ThemeColorResolver::parse(json, &error);
    }

    bool writeFile(const QString &path, const QByteArray &content) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        return file.write(content) == content.size();
    }

    QString bundledThemePath(const QString &relativePath) {
        return QString::fromUtf8(TEST_SOURCE_DIR) +
               QStringLiteral("/src/app/Resources/theme/") + relativePath;
    }

    QByteArray readBundledThemeFile(const QString &relativePath) {
        QFile file(bundledThemePath(relativePath));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return file.readAll();
    }

    QByteArray variantManifest(const QString &name, const QString &colorType) {
        return QStringLiteral(R"JSON({
    "name": "%1",
    "colorType": "%2",
    "colors": "colors.json",
    "styleSheets": ["base.qss"],
    "appColorPalette": "app-color-palette.json",
    "lyricStyleSheet": "lyric.qss"
})JSON")
            .arg(name, colorType)
            .toUtf8();
    }

    // Creates a complete external theme family with the requested variants.
    bool writeExternalFamily(const QString &root, const QString &familyId,
                             const QStringList &variants, const QString &author = QStringLiteral("Test")) {
        const auto familyDir = QDir(root).filePath(familyId);
        if (!QDir().mkpath(familyDir))
            return false;

        QString variantsJson;
        for (const auto &variant : variants) {
            if (!variantsJson.isEmpty())
                variantsJson += QStringLiteral(", ");
            variantsJson += QStringLiteral("\"%1\"").arg(variant);
        }
        const auto themeManifest = QStringLiteral(R"JSON({
    "name": "%1",
    "author": "%2",
    "variants": [%3]
})JSON")
                                       .arg(familyId, author, variantsJson)
                                       .toUtf8();
        if (!writeFile(QDir(familyDir).filePath(QStringLiteral("theme.json")), themeManifest))
            return false;
        if (!writeFile(QDir(familyDir).filePath(QStringLiteral("base.qss")),
                       readBundledThemeFile(QStringLiteral("lite/base.qss"))))
            return false;
        if (!writeFile(QDir(familyDir).filePath(QStringLiteral("lyric.qss")),
                       readBundledThemeFile(QStringLiteral("lite/lyricwrapview.qss"))))
            return false;
        if (!writeFile(QDir(familyDir).filePath(QStringLiteral("app-color-palette.json")),
                       readBundledThemeFile(QStringLiteral("lite/dark/app-color-palette.json"))))
            return false;

        for (const auto &variant : variants) {
            const auto variantDir = QDir(familyDir).filePath(variant);
            if (!QDir().mkpath(variantDir))
                return false;
            const auto colorType =
                variant == QStringLiteral("light") ? QStringLiteral("light") : QStringLiteral("dark");
            if (!writeFile(QDir(variantDir).filePath(QStringLiteral("manifest.json")),
                           variantManifest(QStringLiteral("%1 %2").arg(familyId, variant),
                                           colorType)))
                return false;
            if (!writeFile(QDir(variantDir).filePath(QStringLiteral("colors.json")),
                           readBundledThemeFile(QStringLiteral("lite/%1/colors.json").arg(variant))))
                return false;
        }
        return true;
    }

}

namespace {
    struct ThemeEnvironment {
        ThemeEnvironment() {
            themeRootWasSet = qEnvironmentVariableIsSet("DS_EDITOR_THEME_DIR");
            previousThemeRoot = qgetenv("DS_EDITOR_THEME_DIR");
            qunsetenv("DS_EDITOR_THEME_DIR");
        }

        ~ThemeEnvironment() {
            if (themeRootWasSet)
                qputenv("DS_EDITOR_THEME_DIR", previousThemeRoot);
            else
                qunsetenv("DS_EDITOR_THEME_DIR");
        }

        QByteArray previousThemeRoot;
        bool themeRootWasSet = false;
    };
}

void GuiComponentTests::validColorsAndSubstitution() {
    ThemeEnvironment fixture;
    const QByteArray json = R"JSON({
        "palette": {
            "neutral.base": "#123456",
            "accent.base": "oklch(70% 0.12 260 / 50%)"
        },
        "tokens": {
            "surface.window": "{neutral.base}",
            "border.focus": "{accent.base}",
            "icon.focus": "{border.focus}"
        }
    })JSON";

    QString error;
    const auto colors = parse(json, error);
    QVERIFY2((colors.has_value()), qPrintable(QStringLiteral("valid colors should parse") +
                                              QStringLiteral(": ") + error));

    QCOMPARE((colors->tokens.value(QStringLiteral("surface.window"))), (QColor("#123456")));
    QCOMPARE((colors->tokens.value(QStringLiteral("border.focus")).alpha()), (128));
    QCOMPARE((colors->tokens.value(QStringLiteral("icon.focus"))),
             (colors->tokens.value(QStringLiteral("border.focus"))));

    QSet<QString> usedTokens;
    const auto styleSheet = ThemeColorResolver::applyToStyleSheet(
        QStringLiteral("* { color: ${surface.window}; border-color: ${icon.focus}; }"),
        *colors, &usedTokens, &error);
    QVERIFY2((styleSheet.has_value()),
             qPrintable(QStringLiteral("valid placeholders should resolve") + QStringLiteral(": ") +
                        error));
    QVERIFY2((styleSheet->contains(QStringLiteral("#123456"))),
             qPrintable(QStringLiteral("opaque color should use #RRGGBB")));
    QVERIFY2((!styleSheet->contains(QStringLiteral("${"))),
             qPrintable(QStringLiteral("resolved QSS should contain no placeholders")));
    QCOMPARE((usedTokens),
             (QSet<QString>({QStringLiteral("surface.window"), QStringLiteral("icon.focus")})));
}

void GuiComponentTests::invalidDefinitions_data() {
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("expectedError");
    QTest::newRow("unknown-alias")
        << QByteArray(
               R"JSON({"palette":{"neutral.base":"#000"},"tokens":{"surface.window":"{missing.color}"}})JSON")
        << QStringLiteral("Unknown color alias");
    QTest::newRow("alias-cycle")
        << QByteArray(
               R"JSON({"palette":{"neutral.base":"#000"},"tokens":{"surface.one":"{surface.two}","surface.two":"{surface.one}"}})JSON")
        << QStringLiteral("alias cycle");
    QTest::newRow("out-of-range-oklch")
        << QByteArray(
               R"JSON({"palette":{"neutral.base":"oklch(120% 0.1 20)"},"tokens":{"surface.window":"#000"}})JSON")
        << QStringLiteral("out of range");
    QTest::newRow("cross-section-duplicate")
        << QByteArray(
               R"JSON({"palette":{"surface.window":"#000"},"tokens":{"surface.window":"#fff"}})JSON")
        << QStringLiteral("both palette and tokens");
    QTest::newRow("same-object-duplicate")
        << QByteArray(
               R"JSON({"palette":{"neutral.base":"#000","neutral.base":"#fff"},"tokens":{"surface.window":"#000"}})JSON")
        << QStringLiteral("Duplicate JSON key");
    QTest::newRow("palette-alias")
        << QByteArray(
               R"JSON({"palette":{"neutral.base":"{neutral.other}"},"tokens":{"surface.window":"#000"}})JSON")
        << QStringLiteral("Unsupported color literal");
    QTest::newRow("escaped-key-duplicate")
        << QByteArray(
               R"JSON({"palette":{"neutral.base":"#000","neutral.\u0062ase":"#fff"},"tokens":{"surface.window":"{neutral.base}"}})JSON")
        << QStringLiteral("Duplicate JSON key");
    QTest::newRow("palette-array")
        << QByteArray(R"JSON({"palette":["#000","#fff"],"tokens":{"surface.window":"#000"}})JSON")
        << QStringLiteral("requires object fields");
    QTest::newRow("empty-tokens")
        << QByteArray(R"JSON({"palette":{"neutral.base":"#000"},"tokens":{}})JSON")
        << QStringLiteral("must not be empty");
    QTest::newRow("numeric-palette-value")
        << QByteArray(
               R"JSON({"palette":{"neutral.base":0},"tokens":{"surface.window":"#000"}})JSON")
        << QStringLiteral("must be a color string");
    QTest::newRow("non-string-token-value")
        << QByteArray(
               R"JSON({"palette":{"neutral.base":"#000"},"tokens":{"surface.window":false}})JSON")
        << QStringLiteral("must be a color string or alias");
    QTest::newRow("invalid-color-key")
        << QByteArray(
               R"JSON({"palette":{"neutral base":"#000"},"tokens":{"surface.window":"#000"}})JSON")
        << QStringLiteral("Invalid color key");
}

void GuiComponentTests::invalidDefinitions() {
    ThemeEnvironment fixture;
    QFETCH(QByteArray, json);
    QFETCH(QString, expectedError);
    QString error;
    const auto colors = parse(json, error);
    QVERIFY2(!colors, qPrintable(error));
    QVERIFY2(error.contains(expectedError), qPrintable(error));
}

void GuiComponentTests::invalidPlaceholders_data() {
    QTest::addColumn<QString>("styleSheet");
    QTest::addColumn<QString>("expectedError");
    QTest::newRow("palette-reference") << QStringLiteral("* { color: ${neutral.base}; }")
                                       << QStringLiteral("references palette directly");
    QTest::newRow("unknown-token") << QStringLiteral("* { color: ${text.unknown}; }")
                                   << QStringLiteral("Unknown QSS color token");
    QTest::newRow("malformed-token")
        << QStringLiteral("* { color: ${surface.window; }") << QStringLiteral("Malformed");
    QTest::newRow("unterminated-placeholder")
        << QStringLiteral("* { color: ${surface.window;") << QStringLiteral("Malformed");
}

void GuiComponentTests::invalidPlaceholders() {
    ThemeEnvironment fixture;
    QFETCH(QString, styleSheet);
    QFETCH(QString, expectedError);
    const QByteArray json = R"JSON({
        "palette": {"neutral.base": "#000"},
        "tokens": {"surface.window": "{neutral.base}"}
    })JSON";
    QString error;
    const auto colors = parse(json, error);
    QVERIFY2(colors.has_value(), qPrintable(error));
    const auto result = ThemeColorResolver::applyToStyleSheet(styleSheet, *colors, nullptr, &error);
    QVERIFY2(!result, qPrintable(error));
    QVERIFY2(error.contains(expectedError), qPrintable(error));
}

void GuiComponentTests::appearanceThemePreference() {
    ThemeEnvironment fixture;
    AppearanceOption option;
    QCOMPARE((option.themeId), (ThemeIds::defaultThemeId()));
    QCOMPARE((option.themeMode), (ThemeIds::defaultThemeMode()));
    QCOMPARE((option.value().value(QStringLiteral("themeId")).toString()),
             (ThemeIds::defaultThemeId()));
    QCOMPARE((option.value().value(QStringLiteral("themeMode")).toString()),
             (ThemeIds::defaultThemeMode()));

    option.load(QJsonObject{
        {QStringLiteral("themeId"), QStringLiteral("neutral")},
        {QStringLiteral("themeMode"), ThemeIds::lightModeId()}
    });
    QCOMPARE((option.themeId), (QStringLiteral("neutral")));
    QCOMPARE((option.themeMode), (ThemeIds::lightModeId()));
    QCOMPARE((option.value().value(QStringLiteral("themeId")).toString()),
             (QStringLiteral("neutral")));
    QCOMPARE((option.value().value(QStringLiteral("themeMode")).toString()),
             (ThemeIds::lightModeId()));

    option.load(QJsonObject{
        {QStringLiteral("themeId"), QStringLiteral("bad/id")},
        {QStringLiteral("themeMode"), QStringLiteral("midnight")}
    });
    QCOMPARE((option.themeId), (QStringLiteral("neutral")));
    QCOMPARE((option.themeMode), (ThemeIds::lightModeId()));

    for (const auto &legacyMode : {ThemeIds::systemModeId(), ThemeIds::lightModeId(),
                                   ThemeIds::darkModeId()}) {
        AppearanceOption migrated;
        migrated.load(QJsonObject{{QStringLiteral("themeId"), legacyMode}});
        QCOMPARE(migrated.themeId, ThemeIds::defaultThemeId());
        QCOMPARE(migrated.themeMode, legacyMode);
    }
}

void GuiComponentTests::bundledStyleSheets() {
    ThemeEnvironment fixture;
    const QString themeRoot =
        QString::fromUtf8(TEST_SOURCE_DIR) + QStringLiteral("/src/app/Resources/theme");
    QDir families(themeRoot);
    for (const auto &family : families.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto familyPath = families.filePath(family);
        QStringList styleSheetPaths;
        for (const auto &entry : QDir(familyPath).entryList({QStringLiteral("*.qss")}, QDir::Files))
            styleSheetPaths.append(QDir(familyPath).filePath(entry));
        for (const auto &variant : QDir(familyPath).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const auto variantPath = QDir(familyPath).filePath(variant);
            QFile file(QDir(variantPath).filePath(QStringLiteral("colors.json")));
            QVERIFY2((file.open(QIODevice::ReadOnly)),
                     qPrintable(QStringLiteral("bundled colors.json should open for stylesheet "
                                               "test: ") +
                                family + QLatin1Char('/') + variant + QStringLiteral(": ") +
                                file.errorString()));
            QString error;
            const auto colors = parse(file.readAll(), error);
            QVERIFY2((colors.has_value()),
                     qPrintable(QStringLiteral("bundled colors should parse: ") + family +
                                QLatin1Char('/') + variant + QStringLiteral(": ") + error));

            QStringList variantStyleSheets = styleSheetPaths;
            for (const auto &entry :
                 QDir(variantPath).entryList({QStringLiteral("*.qss")}, QDir::Files))
                variantStyleSheets.append(QDir(variantPath).filePath(entry));
            for (const auto &styleSheetPath : variantStyleSheets) {
                QFile styleSheetFile(styleSheetPath);
                QVERIFY2((styleSheetFile.open(QIODevice::ReadOnly)),
                         qPrintable(QStringLiteral("bundled stylesheet should open") +
                                    QStringLiteral(": ") + styleSheetFile.errorString()));
                const auto resolved = ThemeColorResolver::applyToStyleSheet(
                    QString::fromUtf8(styleSheetFile.readAll()), *colors, nullptr, &error);
                QVERIFY2((resolved.has_value()),
                         qPrintable(QStringLiteral("bundled stylesheet tokens should resolve") +
                                    QStringLiteral(": ") + styleSheetFile.fileName() +
                                    QStringLiteral(": ") + error));
            }
        }
    }
}

void GuiComponentTests::externalThemeRoot_data() {
    QTest::addColumn<QString>("brokenFile");
    QTest::addColumn<QByteArray>("replacement");
    QTest::addColumn<bool>("remove");
    QTest::newRow("valid-theme") << QString{} << QByteArray{} << false;
    QTest::newRow("malformed-theme-manifest")
        << QStringLiteral("theme.json") << QByteArray("{") << false;
    QTest::newRow("malformed-variant-manifest")
        << QStringLiteral("dark/manifest.json") << QByteArray("{") << false;
    QTest::newRow("missing-colors") << QStringLiteral("dark/colors.json") << QByteArray{} << true;
    QTest::newRow("invalid-colors") << QStringLiteral("dark/colors.json") << QByteArray("{")
                                    << false;
    QTest::newRow("invalid-palette-color")
        << QStringLiteral("app-color-palette.json")
        << QByteArray(R"({"baseColors":["not-a-color"]})") << false;
    QTest::newRow("missing-palette") << QStringLiteral("app-color-palette.json") << QByteArray{}
                                      << true;
    QTest::newRow("malformed-palette") << QStringLiteral("app-color-palette.json") << QByteArray("[")
                                       << false;
    QTest::newRow("missing-stylesheet") << QStringLiteral("base.qss") << QByteArray{} << true;
    QTest::newRow("unresolved-stylesheet-color")
        << QStringLiteral("base.qss") << QByteArray("* { color: ${missing.token}; }") << false;
    QTest::newRow("missing-lyric-style") << QStringLiteral("lyric.qss") << QByteArray{} << true;
    QTest::newRow("unresolved-lyric-color")
        << QStringLiteral("lyric.qss") << QByteArray("* { color: ${missing.token}; }") << false;
}

void GuiComponentTests::externalThemeRoot() {
    QFETCH(QString, brokenFile);
    QFETCH(QByteArray, replacement);
    QFETCH(bool, remove);
    ThemeEnvironment fixture;
    QTemporaryDir tempDir;
    QVERIFY2((tempDir.isValid()),
             qPrintable(QStringLiteral("temporary theme root should be created")));

    QVERIFY(writeExternalFamily(tempDir.path(), QStringLiteral("external-test"),
                                {QStringLiteral("dark")}));

    qputenv("DS_EDITOR_THEME_DIR", tempDir.path().toUtf8());
    const auto candidates = ThemeLoader::themeCandidates();
    QVERIFY2((candidates.contains(QStringLiteral("external-test"))),
             qPrintable(QStringLiteral("external theme should be discoverable")));

    const auto loaded = ThemeLoader::load(QStringLiteral("external-test"), QStringLiteral("dark"));
    QVERIFY2((loaded.has_value()), qPrintable(QStringLiteral("external theme should load") +
                                              QStringLiteral(": ") + ThemeLoader::lastError()));
    QCOMPARE((loaded->name), (QStringLiteral("external-test dark")));
    QCOMPARE((loaded->familyId), (QStringLiteral("external-test")));
    QCOMPARE((loaded->variantId), (QStringLiteral("dark")));
    QVERIFY2((loaded->styleSheet.contains(QStringLiteral("#"))),
             qPrintable(QStringLiteral("external QSS should be resolved")));
    if (!brokenFile.isEmpty()) {
        auto *manager = ThemeManager::instance();
        const auto previousThemeId = manager->currentThemeId();
        const auto previousVariantId = manager->currentVariantId();
        const auto restoreTheme = qScopeGuard([&] {
            if (!previousThemeId.isEmpty() && !previousVariantId.isEmpty())
                manager->applyTheme(previousThemeId, previousVariantId);
        });
        QVERIFY(manager->applyTheme(QStringLiteral("lite"), QStringLiteral("dark")));
        const auto beforeId = manager->currentThemeId();
        const auto beforeVariant = manager->currentVariantId();
        const auto beforeStyle = manager->styleSheet();
        const auto beforeLyricStyle = manager->lyricStyleSheet();
        const auto beforePalette = manager->currentPaletteColors();
        const auto beforeColor = manager->semanticColor(QStringLiteral("icon.primary"));
        QSignalSpy changed(manager, &ThemeManager::themeChanged);
        const auto path = QDir(tempDir.path())
                              .filePath(QStringLiteral("external-test/") + brokenFile);
        QFile original(path);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const auto originalBytes = original.readAll();
        original.close();
        QVERIFY(remove ? QFile::remove(path) : writeFile(path, replacement));
        QVERIFY(!manager->applyTheme(QStringLiteral("external-test"), QStringLiteral("dark")));
        QVERIFY(!ThemeLoader::lastError().isEmpty());
        QCOMPARE(manager->currentThemeId(), beforeId);
        QCOMPARE(manager->currentVariantId(), beforeVariant);
        QCOMPARE(manager->styleSheet(), beforeStyle);
        QCOMPARE(manager->lyricStyleSheet(), beforeLyricStyle);
        QCOMPARE(manager->currentPaletteColors(), beforePalette);
        QCOMPARE(manager->semanticColor(QStringLiteral("icon.primary")), beforeColor);
        QVERIFY(changed.isEmpty());
        QVERIFY(writeFile(path, originalBytes));
        QVERIFY2(manager->applyTheme(QStringLiteral("external-test"), QStringLiteral("dark")),
                 qPrintable(ThemeLoader::lastError()));
        QCOMPARE(manager->currentThemeId(), QStringLiteral("external-test"));
        QCOMPARE(manager->currentVariantId(), QStringLiteral("dark"));
        QCOMPARE(changed.size(), 1);
        QVERIFY(manager->styleSheet().contains(QStringLiteral("#")));
        QVERIFY(manager->lyricStyleSheet().contains(QStringLiteral("#")));
    }
    qunsetenv("DS_EDITOR_THEME_DIR");
}

void GuiComponentTests::bundledThemeLoadingAndFallback() {
    ThemeEnvironment fixture;
    qunsetenv("DS_EDITOR_THEME_DIR");

    const auto lite = ThemeLoader::familyInfo(QStringLiteral("lite"));
    QVERIFY2(lite.has_value(), qPrintable(ThemeLoader::lastError()));
    QCOMPARE(lite->name, QStringLiteral("Lite"));
    QCOMPARE(lite->variants.size(), 2);

    const auto neutral = ThemeLoader::familyInfo(QStringLiteral("neutral"));
    QVERIFY2(neutral.has_value(), qPrintable(ThemeLoader::lastError()));
    QCOMPARE(neutral->name, QStringLiteral("Neutral"));

    const auto families = ThemeLoader::themeFamilies();
    const auto familyIds = [&families] {
        QStringList ids;
        for (const auto &family : families)
            ids.append(family.id);
        return ids;
    }();
    QVERIFY(familyIds.contains(QStringLiteral("lite")));
    QVERIFY(familyIds.contains(QStringLiteral("neutral")));

    struct Variant {
        QString family;
        QString variant;
        ThemeColorType colorType;
    };
    for (const auto &expected : {Variant{QStringLiteral("lite"), QStringLiteral("dark"),
                                         ThemeColorType::Dark},
                                 Variant{QStringLiteral("lite"), QStringLiteral("light"),
                                         ThemeColorType::Light},
                                 Variant{QStringLiteral("neutral"), QStringLiteral("dark"),
                                         ThemeColorType::Dark},
                                 Variant{QStringLiteral("neutral"), QStringLiteral("light"),
                                         ThemeColorType::Light}}) {
        const auto loaded = ThemeLoader::load(expected.family, expected.variant);
        QVERIFY2(loaded.has_value(),
                 qPrintable(QStringLiteral("bundled theme should load: ") + expected.family +
                            QLatin1Char('/') + expected.variant + QStringLiteral(": ") +
                            ThemeLoader::lastError()));
        QCOMPARE(loaded->familyId, expected.family);
        QCOMPARE(loaded->variantId, expected.variant);
        QCOMPARE(loaded->colorType, expected.colorType);
    }

    // Neutral keeps the Lite layout but removes the blue tint from its greys.
    const auto liteDark = ThemeLoader::load(QStringLiteral("lite"), QStringLiteral("dark"));
    const auto neutralDark = ThemeLoader::load(QStringLiteral("neutral"), QStringLiteral("dark"));
    QVERIFY(liteDark && neutralDark);
    QVERIFY(liteDark->semanticColors.value(QStringLiteral("surface.window")) !=
            neutralDark->semanticColors.value(QStringLiteral("surface.window")));

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const auto overrideDir = QDir(tempDir.path()).filePath(QStringLiteral("lite"));
    QVERIFY(QDir().mkpath(overrideDir));
    QVERIFY2((writeFile(QDir(overrideDir).filePath(QStringLiteral("theme.json")), "{}")),
             qPrintable(QStringLiteral("invalid override manifest should be writable")));

    qputenv("DS_EDITOR_THEME_DIR", tempDir.path().toUtf8());
    const auto invalidOverride = ThemeLoader::load(QStringLiteral("lite"), QStringLiteral("dark"));
    QVERIFY2((!invalidOverride),
             qPrintable(QStringLiteral("invalid external override should fail atomically")));
    QVERIFY(!ThemeManager::instance()->applyTheme(QStringLiteral("lite"), QStringLiteral("dark")));
    QVERIFY(ThemeLoader::lastError().contains(overrideDir));
    qunsetenv("DS_EDITOR_THEME_DIR");

    const auto bundledAfterFailure =
        ThemeLoader::load(QStringLiteral("lite"), QStringLiteral("dark"));
    QVERIFY2(
        (bundledAfterFailure.has_value()),
        qPrintable(QStringLiteral("bundled theme should remain available after override failure") +
                   QStringLiteral(": ") + ThemeLoader::lastError()));
}

void GuiComponentTests::singleVariantFamilyResolution() {
    ThemeEnvironment fixture;
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QVERIFY(writeExternalFamily(tempDir.path(), QStringLiteral("solo"),
                                {QStringLiteral("dark")}));
    qputenv("DS_EDITOR_THEME_DIR", tempDir.path().toUtf8());

    auto *manager = ThemeManager::instance();
    const auto restore = qScopeGuard(
        [&] { manager->applyThemeSelection(ThemeIds::defaultThemeId(), ThemeIds::darkModeId()); });

    // A single-variant family stays on its only variant for every appearance mode.
    QVERIFY2(manager->applyThemeSelection(QStringLiteral("solo"), ThemeIds::lightModeId()),
             qPrintable(ThemeLoader::lastError()));
    QCOMPARE(manager->currentThemeId(), QStringLiteral("solo"));
    QCOMPARE(manager->currentVariantId(), QStringLiteral("dark"));
    QCOMPARE(manager->colorType(), ThemeColorType::Dark);

    QVERIFY2(manager->applyThemeSelection(QStringLiteral("solo"), ThemeIds::systemModeId()),
             qPrintable(ThemeLoader::lastError()));
    QCOMPARE(manager->currentThemeId(), QStringLiteral("solo"));
    QCOMPARE(manager->currentVariantId(), QStringLiteral("dark"));

    // An unknown family falls back to the default family without losing the preference.
    QVERIFY2(manager->applyThemeSelection(QStringLiteral("missing-family"), ThemeIds::lightModeId()),
             qPrintable(ThemeLoader::lastError()));
    QCOMPARE(manager->currentThemeId(), ThemeIds::defaultThemeId());
    QCOMPARE(manager->currentVariantId(), QStringLiteral("light"));
    qunsetenv("DS_EDITOR_THEME_DIR");
}

void GuiComponentTests::brokenVariantFallsBackWithinFamily() {
    ThemeEnvironment fixture;
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QVERIFY(writeExternalFamily(tempDir.path(), QStringLiteral("dual"),
                                {QStringLiteral("dark"), QStringLiteral("light")}));
    qputenv("DS_EDITOR_THEME_DIR", tempDir.path().toUtf8());

    // Break the light variant; a light preference should still use the family's dark variant.
    QVERIFY(writeFile(QDir(tempDir.path())
                          .filePath(QStringLiteral("dual/light/colors.json")),
                      "{"));

    auto *manager = ThemeManager::instance();
    const auto restore = qScopeGuard(
        [&] { manager->applyThemeSelection(ThemeIds::defaultThemeId(), ThemeIds::darkModeId()); });
    QVERIFY2(manager->applyThemeSelection(QStringLiteral("dual"), ThemeIds::lightModeId()),
             qPrintable(ThemeLoader::lastError()));
    QCOMPARE(manager->currentThemeId(), QStringLiteral("dual"));
    QCOMPARE(manager->currentVariantId(), QStringLiteral("dark"));
    QCOMPARE(manager->colorType(), ThemeColorType::Dark);

    // A malformed manifest must not hide a healthy sibling variant.
    QVERIFY(writeFile(
        QDir(tempDir.path()).filePath(QStringLiteral("dual/light/manifest.json")), "{"));
    const auto healthySibling = ThemeLoader::familyInfo(QStringLiteral("dual"));
    QVERIFY2(healthySibling.has_value(), qPrintable(ThemeLoader::lastError()));
    QCOMPARE(healthySibling->variants.size(), 1);
    QCOMPARE(healthySibling->variants.first().id, QStringLiteral("dark"));
    QVERIFY2(manager->applyThemeSelection(QStringLiteral("dual"), ThemeIds::lightModeId()),
             qPrintable(ThemeLoader::lastError()));
    QCOMPARE(manager->currentThemeId(), QStringLiteral("dual"));
    QCOMPARE(manager->currentVariantId(), QStringLiteral("dark"));
    qunsetenv("DS_EDITOR_THEME_DIR");
}

void GuiComponentTests::iconPalette_data() {
    QTest::addColumn<QString>("familyId");
    QTest::addColumn<QString>("variantId");
    QTest::newRow("lite-dark") << QStringLiteral("lite") << QStringLiteral("dark");
    QTest::newRow("lite-light") << QStringLiteral("lite") << QStringLiteral("light");
    QTest::newRow("neutral-dark") << QStringLiteral("neutral") << QStringLiteral("dark");
    QTest::newRow("neutral-light") << QStringLiteral("neutral") << QStringLiteral("light");
}

void GuiComponentTests::iconPalette() {
    ThemeEnvironment fixture;
    QFETCH(QString, familyId);
    QFETCH(QString, variantId);
    const auto definition = ThemeLoader::load(familyId, variantId);
    QVERIFY2(definition.has_value(), qPrintable(ThemeLoader::lastError()));
    auto *manager = ThemeManager::instance();
    QVERIFY2(manager->applyTheme(familyId, variantId), qPrintable(ThemeLoader::lastError()));

    const auto primary = definition->semanticColors.value(QStringLiteral("icon.primary"));
    const auto disabled = definition->semanticColors.value(QStringLiteral("icon.disabled"));
    QVERIFY(primary.isValid());
    QVERIFY(disabled.isValid());
    QCOMPARE(manager->semanticColor(QStringLiteral("icon.primary")), primary);
    QCOMPARE(manager->semanticColor(QStringLiteral("icon.disabled")), disabled);
    const auto palette = IconUtils::defaultActionPalette();
    QCOMPARE(palette.normal, primary);
    QCOMPARE(palette.active, primary);
    QCOMPARE(palette.selected, primary);
    QCOMPARE(palette.disabled, disabled);
}

void GuiComponentTests::systemThemeNotificationsPublishColorsAndStyles() {
    ThemeEnvironment fixture;
    auto *manager = ThemeManager::instance();
    auto *hints = QGuiApplication::styleHints();
    const auto previousTheme = manager->currentThemeId();
    const auto previousVariant = manager->currentVariantId();
    const auto previousScheme = hints->colorScheme();
    auto *previousPlatform = QGuiApplicationPrivate::platform_theme;
    ControlledPlatformTheme platform;
    const auto restore = qScopeGuard([&] {
        QGuiApplicationPrivate::platform_theme = previousPlatform;
        const QSignalBlocker blocker(hints);
        if (!previousTheme.isEmpty() && !previousVariant.isEmpty())
            manager->applyTheme(previousTheme, previousVariant);
        hints->setColorScheme(previousScheme);
    });
    QGuiApplicationPrivate::platform_theme = &platform;
    QSignalSpy changed(manager, &ThemeManager::themeChanged);
    QVERIFY(manager->applyThemeSelection(ThemeIds::defaultThemeId(), ThemeIds::systemModeId()));
    QCOMPARE(manager->currentThemeId(), ThemeIds::defaultThemeId());
    QCOMPARE(manager->currentVariantId(), QStringLiteral("dark"));
    const auto darkStyle = manager->styleSheet();
    const auto darkIcon = manager->semanticColor(QStringLiteral("icon.primary"));
    changed.clear();

    platform.changeSystemScheme(Qt::ColorScheme::Light);
    QCOMPARE(manager->currentThemeId(), ThemeIds::defaultThemeId());
    QCOMPARE(manager->currentVariantId(), QStringLiteral("light"));
    QCOMPARE(changed.size(), 1);
    QVERIFY(manager->styleSheet() != darkStyle);
    QVERIFY(manager->semanticColor(QStringLiteral("icon.primary")) != darkIcon);
    QCOMPARE(IconUtils::defaultActionPalette().normal,
             manager->semanticColor(QStringLiteral("icon.primary")));

    platform.changeSystemScheme(Qt::ColorScheme::Dark);
    QCOMPARE(manager->currentVariantId(), QStringLiteral("dark"));
    QCOMPARE(changed.size(), 2);
    QCOMPARE(manager->styleSheet(), darkStyle);
    QCOMPARE(manager->semanticColor(QStringLiteral("icon.primary")), darkIcon);

    QVERIFY(manager->applyThemeSelection(ThemeIds::defaultThemeId(), ThemeIds::lightModeId()));
    QCOMPARE(manager->currentVariantId(), QStringLiteral("light"));
    const auto lightStyle = manager->styleSheet();
    changed.clear();
    platform.requestColorScheme(Qt::ColorScheme::Dark);
    QCOMPARE(manager->currentVariantId(), QStringLiteral("light"));
    QVERIFY(changed.isEmpty());
    QCOMPARE(manager->styleSheet(), lightStyle);
}

void GuiComponentTests::failedThemeKeepsSemanticColors() {
    ThemeEnvironment fixture;
    auto *manager = ThemeManager::instance();
    QVERIFY(manager->applyTheme(QStringLiteral("lite"), QStringLiteral("dark")));
    const auto previousThemeId = manager->currentThemeId();
    const auto previousVariantId = manager->currentVariantId();
    const auto previousPrimary = manager->semanticColor(QStringLiteral("icon.primary"));
    const auto previousDisabled = manager->semanticColor(QStringLiteral("icon.disabled"));

    QVERIFY(!manager->applyTheme(QStringLiteral("missing-theme"), QStringLiteral("dark")));
    QVERIFY(!manager->applyTheme(QStringLiteral("lite"), QStringLiteral("missing-variant")));
    QCOMPARE(manager->currentThemeId(), previousThemeId);
    QCOMPARE(manager->currentVariantId(), previousVariantId);
    QCOMPARE(manager->semanticColor(QStringLiteral("icon.primary")), previousPrimary);
    QCOMPARE(manager->semanticColor(QStringLiteral("icon.disabled")), previousDisabled);
    const auto palette = IconUtils::defaultActionPalette();
    QCOMPARE(palette.normal, previousPrimary);
    QCOMPARE(palette.active, previousPrimary);
    QCOMPARE(palette.selected, previousPrimary);
    QCOMPARE(palette.disabled, previousDisabled);
}
