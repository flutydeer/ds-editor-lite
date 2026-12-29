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

bool ThemeManager::initialize(const QString &themeId) {
    m_observedThemePreferenceId = normalizedThemePreferenceId(themeId);
    return applyThemePreference(themeId);
}

bool ThemeManager::applyTheme(const QString &themeId) {
    if (!applyThemeInternal(themeId, ColorSchemePolicy::Explicit))
        return false;

    m_followSystemTheme = false;
    return true;
}

bool ThemeManager::applyThemePreference(const QString &themePreferenceId) {
    const auto publish = prepareThemePreference(themePreferenceId);
    if (!publish)
        return false;
    publish();
    return true;
}

std::function<void()> ThemeManager::prepareThemePreference(const QString &themePreferenceId) {
    const auto normalizedThemeId = normalizedThemePreferenceId(themePreferenceId);
    const auto shouldFollowSystem = normalizedThemeId == ThemeIds::systemThemePreferenceId();
    const auto themeId =
        shouldFollowSystem ? systemThemeId() : ThemeIds::themeIdForPreference(normalizedThemeId);
    auto definition = ThemeLoader::load(themeId);
    if (!definition)
        return {};
    return [manager = QPointer(this), definition = std::move(*definition), shouldFollowSystem] {
        if (!manager)
            return;
        manager->m_followSystemTheme = shouldFollowSystem;
        manager->publishTheme(definition, shouldFollowSystem ? ColorSchemePolicy::FollowSystem
                                                             : ColorSchemePolicy::Explicit);
    };
}

bool ThemeManager::applyThemeInternal(const QString &themeId,
                                      const ColorSchemePolicy colorSchemePolicy) {
    auto def = ThemeLoader::load(themeId);
    if (!def)
        return false;
    publishTheme(*def, colorSchemePolicy);
    return true;
}

void ThemeManager::publishTheme(const ThemeDefinition &def,
                                const ColorSchemePolicy colorSchemePolicy) {
    // Store the loaded palette; AppColorPalette (app) pulls it on themeChanged.
    m_paletteColors = def.paletteColors;

    // Store state
    m_currentThemeId = def.folderName;
    m_styleSheet = def.styleSheet;
    m_lyricStyleSheet = def.lyricStyleSheet;
    m_semanticColors = def.semanticColors;
    for (std::size_t i = 0; i < m_colors.size(); ++i)
        m_colors[i] = semanticColor(QString::fromLatin1(themeTokenNames[i]));

    // Map color type string to enum
    if (def.colorType == QStringLiteral("light"))
        m_colorType = ThemeColorType::Light;
    else if (def.colorType == QStringLiteral("highContrast"))
        m_colorType = ThemeColorType::HighContrast;
    else
        m_colorType = ThemeColorType::Dark;

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    const QSignalBlocker blocker(QGuiApplication::styleHints());
    if (colorSchemePolicy == ColorSchemePolicy::FollowSystem) {
        QGuiApplication::styleHints()->unsetColorScheme();
    } else {
        QGuiApplication::styleHints()->setColorScheme(
            m_colorType == ThemeColorType::Light ? Qt::ColorScheme::Light : Qt::ColorScheme::Dark);
    }
#elif QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const QSignalBlocker blocker(QGuiApplication::styleHints());
    QGuiApplication::styleHints()->setColorScheme(
        colorSchemePolicy == ColorSchemePolicy::FollowSystem
            ? Qt::ColorScheme::Unknown
            : (m_colorType == ThemeColorType::Light ? Qt::ColorScheme::Light
                                                    : Qt::ColorScheme::Dark));
#endif

    emit themeChanged(m_currentThemeId);
}

bool ThemeManager::reloadCurrentTheme() {
    if (m_currentThemeId.isEmpty())
        return false;
    if (m_followSystemTheme)
        return applyThemePreference(ThemeIds::systemThemePreferenceId());
    return applyThemeInternal(m_currentThemeId, ColorSchemePolicy::Explicit);
}

// ── Query ────────────────────────────────────────────────────────────────

QString ThemeManager::currentThemeId() const {
    return m_currentThemeId;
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

void ThemeManager::updateThemePreference(const QString &preferredThemeId) {
    const auto normalized = normalizedThemePreferenceId(preferredThemeId);
    if (normalized == m_observedThemePreferenceId)
        return;

    if ((normalized == ThemeIds::systemThemePreferenceId() && m_followSystemTheme) ||
        (normalized != ThemeIds::systemThemePreferenceId() &&
         ThemeIds::themeIdForPreference(normalized) == m_currentThemeId)) {
        m_observedThemePreferenceId = normalized;
        return;
    }

    if (applyThemePreference(normalized)) {
        m_observedThemePreferenceId = normalized;
    } else {
        qWarning().noquote() << "Failed to apply preferred theme" << normalized << ":"
                             << ThemeLoader::lastError();
    }
}

void ThemeManager::onSystemThemeColorChanged() {
    if (!m_followSystemTheme)
        return;
    const auto themeId = systemThemeId();
    if (themeId != m_currentThemeId && !applyThemeInternal(themeId, ColorSchemePolicy::FollowSystem))
        qWarning().noquote() << "Failed to apply system theme" << themeId << ":"
                             << ThemeLoader::lastError();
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

QString ThemeManager::normalizedThemePreferenceId(const QString &themePreferenceId) {
    const auto normalizedThemeId = themePreferenceId.trimmed();
    if (normalizedThemeId.isEmpty())
        return ThemeIds::systemThemePreferenceId();
    return normalizedThemeId;
}

QString ThemeManager::systemThemeId() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    const QSignalBlocker blocker(QGuiApplication::styleHints());
    QGuiApplication::styleHints()->unsetColorScheme();
#elif QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const QSignalBlocker blocker(QGuiApplication::styleHints());
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Unknown);
#endif

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const auto colorScheme = QGuiApplication::styleHints()->colorScheme();
    if (colorScheme == Qt::ColorScheme::Light)
        return ThemeIds::lightThemeId();
#endif
    return ThemeIds::defaultThemeId();
}
