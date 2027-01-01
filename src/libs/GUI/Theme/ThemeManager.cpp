#include <lite/GUI/Theme/ThemeManager.h>

#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Animation/IAnimatable.h>
#include <lite/GUI/Theme/ThemeLoader.h>
#include "ThemeColors.h"

#include <QGuiApplication>
#include <QPointer>
#include <QSignalBlocker>
#include <QStyleHints>
#include <qqml.h>

static void registerThemeColors() {
    qmlRegisterSingletonType<ThemeColors>("DsEditor.Theme", 1, 0, "Theme",
        [](QQmlEngine *, QJSEngine *) { return new ThemeColors; });
}
Q_COREAPP_STARTUP_FUNCTION(registerThemeColors)

ThemeManager::ThemeManager(QObject *parent) : QObject(parent) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
            [this](Qt::ColorScheme) { onSystemThemeColorChanged(); });
#endif
}

ThemeManager::~ThemeManager() = default;

LITE_SINGLETON_IMPLEMENT_INSTANCE(ThemeManager)

QList<QColor> ThemeManager::currentPaletteColors() const {
    return m_paletteColors;
}

// ── Theme loading ────────────────────────────────────────────────────────

bool ThemeManager::initialize(const QString &themeId, const QString &themeMode) {
    m_observedThemeId = normalizedThemeId(themeId);
    m_observedThemeMode = ThemeIds::normalizedThemeModeId(themeMode);
    return applyThemeSelection(m_observedThemeId, m_observedThemeMode);
}

bool ThemeManager::applyTheme(const QString &themeId, const QString &variantId) {
    auto definition = ThemeLoader::load(themeId, variantId);
    if (!definition)
        return false;
    return applyDefinition(*definition, false);
}

bool ThemeManager::applyThemeSelection(const QString &themeId, const QString &themeMode) {
    const auto familyId = normalizedThemeId(themeId);
    const auto mode = ThemeIds::normalizedThemeModeId(themeMode);
    const auto followSystem = mode == ThemeIds::systemModeId();
    const auto requestedScheme = followSystem ? systemColorSchemeId() : mode;

    ResolvedTheme resolved;
    if (!resolveTheme(familyId, requestedScheme, true, &resolved))
        return false;
    return applyDefinition(resolved.definition, followSystem);
}

std::function<void()> ThemeManager::prepareThemeSelection(const QString &themeId,
                                                          const QString &themeMode) {
    const auto familyId = normalizedThemeId(themeId);
    const auto mode = ThemeIds::normalizedThemeModeId(themeMode);
    const bool followSystem = mode == ThemeIds::systemModeId();
    ResolvedTheme primary;
    if (!resolveTheme(familyId, followSystem ? ThemeIds::darkModeId() : mode, true, &primary))
        return {};

    // Reading the system scheme clears the application's override. Prepare both
    // variants so the override stays intact until the settings write commits.
    std::optional<ResolvedTheme> light;
    if (followSystem && !resolveTheme(familyId, ThemeIds::lightModeId(), true, &light.emplace()))
        return {};
    return [manager = QPointer(this), familyId, mode, primary = std::move(primary),
            light = std::move(light)] {
        if (!manager)
            return;
        const bool useLight = light && systemColorSchemeId() == ThemeIds::lightModeId();
        manager->m_observedThemeId = familyId;
        manager->m_observedThemeMode = mode;
        const auto &resolved = useLight ? *light : primary;
        manager->applyDefinition(resolved.definition, light.has_value());
    };
}

bool ThemeManager::reloadCurrentTheme() {
    if (m_currentThemeId.isEmpty() || m_currentVariantId.isEmpty())
        return false;

    if (m_followSystemTheme) {
        ResolvedTheme resolved;
        if (!resolveTheme(m_currentThemeId, systemColorSchemeId(), false, &resolved))
            return false;
        return applyDefinition(resolved.definition, true);
    }

    auto definition = ThemeLoader::load(m_currentThemeId, m_currentVariantId);
    if (!definition)
        return false;
    return applyDefinition(*definition, false);
}

// ── Query ────────────────────────────────────────────────────────────────

QString ThemeManager::currentThemeId() const {
    return m_currentThemeId;
}

QString ThemeManager::currentVariantId() const {
    return m_currentVariantId;
}

ThemeManager::ThemeColorType ThemeManager::colorType() const {
    return m_colorType;
}

QString ThemeManager::styleSheet() const {
    return m_styleSheet;
}

QString ThemeManager::lyricStyleSheet() const {
    return m_lyricStyleSheet;
}

QColor ThemeManager::semanticColor(const QString &token) const {
    return m_semanticColors.value(token);
}

// ── Animation ────────────────────────────────────────────────────────────

void ThemeManager::addAnimationObserver(IAnimatable *object) {
    m_subscribers += object;
    applyAnimationSettings(object);
}

void ThemeManager::removeAnimationObserver(IAnimatable *object) {
    m_subscribers.removeOne(object);
}

// ── Slots ────────────────────────────────────────────────────────────────

void ThemeManager::updateThemeSelection(const QString &themeId, const QString &themeMode) {
    const auto normalizedId = normalizedThemeId(themeId);
    const auto normalizedMode = ThemeIds::normalizedThemeModeId(themeMode);
    if (normalizedId == m_observedThemeId && normalizedMode == m_observedThemeMode)
        return;

    if (applyThemeSelection(normalizedId, normalizedMode)) {
        m_observedThemeId = normalizedId;
        m_observedThemeMode = normalizedMode;
    } else {
        qWarning().noquote() << "Failed to apply preferred theme" << normalizedId << normalizedMode
                             << ":" << ThemeLoader::lastError();
    }
}

void ThemeManager::onSystemThemeColorChanged() {
    if (!m_followSystemTheme)
        return;

    ResolvedTheme resolved;
    if (!resolveTheme(m_currentThemeId, systemColorSchemeId(), true, &resolved)) {
        qWarning().noquote() << "Failed to apply system theme for" << m_currentThemeId << ":"
                             << ThemeLoader::lastError();
        return;
    }
    if (resolved.definition.familyId == m_currentThemeId &&
        resolved.definition.variantId == m_currentVariantId)
        return;
    applyDefinition(resolved.definition, true);
}

// ── Helpers ──────────────────────────────────────────────────────────────

void ThemeManager::applyAnimationSettings(IAnimatable *object) const {
    object->setAnimationEnabled(m_animationEnabled);
    object->setTimeScale(m_animationTimeScale);
}

void ThemeManager::setAnimationSettings(bool enabled, double timeScale) {
    m_animationEnabled = enabled;
    m_animationTimeScale = timeScale;
    for (auto *object : m_subscribers)
        applyAnimationSettings(object);
}

QString ThemeManager::normalizedThemeId(const QString &themeId) {
    const auto trimmed = themeId.trimmed();
    return trimmed.isEmpty() ? ThemeIds::defaultThemeId() : trimmed;
}

QString ThemeManager::systemColorSchemeId() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    const QSignalBlocker blocker(QGuiApplication::styleHints());
    QGuiApplication::styleHints()->unsetColorScheme();
#elif QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const QSignalBlocker blocker(QGuiApplication::styleHints());
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Unknown);
#endif

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light)
        return ThemeIds::lightModeId();
#endif
    return ThemeIds::darkModeId();
}

bool ThemeManager::resolveTheme(const QString &themeId, const QString &requestedScheme,
                                const bool allowDefaultFamilyFallback, ResolvedTheme *resolved) {
    const auto tryFamily = [&](const QString &familyId) -> std::optional<ThemeDefinition> {
        const auto family = ThemeLoader::familyInfo(familyId);
        if (!family)
            return std::nullopt;

        // Prefer the variant matching the requested scheme, then fall back to
        // the family's other variants in declaration order.
        QStringList ordered;
        for (const auto &variant : family->variants) {
            if (themeColorTypeId(variant.colorType) == requestedScheme &&
                !ordered.contains(variant.id))
                ordered.append(variant.id);
        }
        for (const auto &variant : family->variants) {
            if (!ordered.contains(variant.id))
                ordered.append(variant.id);
        }
        for (const auto &variantId : ordered) {
            if (auto definition = ThemeLoader::load(familyId, variantId))
                return definition;
        }
        return std::nullopt;
    };

    if (auto definition = tryFamily(themeId)) {
        resolved->definition = std::move(*definition);
        return true;
    }

    if (allowDefaultFamilyFallback && themeId != ThemeIds::defaultThemeId()) {
        const auto loaderError = ThemeLoader::lastError();
        if (auto definition = tryFamily(ThemeIds::defaultThemeId())) {
            qWarning().noquote() << "Theme" << themeId << "is unavailable (" << loaderError
                                 << "), falling back to" << ThemeIds::defaultThemeId();
            resolved->definition = std::move(*definition);
            return true;
        }
    }
    return false;
}

bool ThemeManager::applyDefinition(const ThemeDefinition &definition, const bool followSystem) {
    // Store the loaded palette; AppColorPalette (app) pulls it on themeChanged.
    m_paletteColors = definition.paletteColors;

    // Store state
    m_currentThemeId = definition.familyId;
    m_currentVariantId = definition.variantId;
    m_styleSheet = definition.styleSheet;
    m_lyricStyleSheet = definition.lyricStyleSheet;
    m_semanticColors = definition.semanticColors;
    for (std::size_t i = 0; i < m_colors.size(); ++i)
        m_colors[i] = semanticColor(QString::fromLatin1(themeTokenNames[i]));
    m_colorType = definition.colorType;
    m_followSystemTheme = followSystem;

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    const QSignalBlocker blocker(QGuiApplication::styleHints());
    if (followSystem) {
        QGuiApplication::styleHints()->unsetColorScheme();
    } else {
        QGuiApplication::styleHints()->setColorScheme(
            m_colorType == ThemeColorType::Light ? Qt::ColorScheme::Light : Qt::ColorScheme::Dark);
    }
#elif QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const QSignalBlocker blocker(QGuiApplication::styleHints());
    QGuiApplication::styleHints()->setColorScheme(
        followSystem ? Qt::ColorScheme::Unknown
                     : (m_colorType == ThemeColorType::Light ? Qt::ColorScheme::Light
                                                             : Qt::ColorScheme::Dark));
#endif

    emit themeChanged(m_currentThemeId);
    return true;
}
