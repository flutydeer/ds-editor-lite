#ifndef THEMEMANAGER_H
#define THEMEMANAGER_H

#include <QColor>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

#include <lite/Core/Singleton.h>
#include <lite/GUI/Theme/ThemeDefinition.h>
#include <lite/ThemeToken.h>
#include <array>
#include <functional>

class IAnimatable;

class ThemeManager : public QObject {
    Q_OBJECT
public:
    using ThemeColorType = ::ThemeColorType;

private:
    explicit ThemeManager(QObject *parent = nullptr);
    ~ThemeManager() override;

public:
    LITE_SINGLETON_DECLARE_INSTANCE(ThemeManager)
    Q_DISABLE_COPY_MOVE(ThemeManager)

    // --- Theme loading ---
    bool initialize(const QString &themeId, const QString &themeMode);
    bool applyTheme(const QString &themeId, const QString &variantId);
    bool applyThemeSelection(const QString &themeId, const QString &themeMode);
    [[nodiscard]] std::function<void()> prepareThemeSelection(const QString &themeId,
                                                              const QString &themeMode);
    bool reloadCurrentTheme();

    // --- Query ---
    QString currentThemeId() const;
    QString currentVariantId() const;
    ThemeColorType colorType() const;
    // Compatibility stylesheet for format dialogs.
    QString styleSheet() const;
    QString lyricStyleSheet() const;
    [[nodiscard]] QColor semanticColor(const QString &token) const;
    [[nodiscard]] QColor semanticColor(ThemeToken token) const {
        return m_colors.at(static_cast<std::size_t>(token));
    }
    [[nodiscard]] QColor semanticColor(ThemeToken token, const QColor &fallback) const {
        const auto color = semanticColor(token);
        return color.isValid() ? color : fallback;
    }
    void applyColor(QColor &target, ThemeToken token) const {
        target = semanticColor(token, target);
    }

    // --- Animation ---
    void addAnimationObserver(IAnimatable *object);
    void removeAnimationObserver(IAnimatable *object);

signals:
    void themeChanged(const QString &themeId);

public:
    // Theme selection and animation settings are pushed in by app code (which
    // reads AppOptions), so the theme system carries no settings dependency.
    void updateThemeSelection(const QString &themeId, const QString &themeMode);
    void setAnimationSettings(bool enabled, double timeScale);

    // The app owns its color palette; the theme system just loads the palette
    // colors and exposes them here. AppColorPalette (app) pulls on themeChanged.
    [[nodiscard]] QList<QColor> currentPaletteColors() const;

public slots:
    void onSystemThemeColorChanged();

private:
    struct ResolvedTheme {
        ThemeDefinition definition;
    };

    void applyAnimationSettings(IAnimatable *object) const;
    static QString normalizedThemeId(const QString &themeId);
    static QString systemColorSchemeId();
    bool resolveTheme(const QString &themeId, const QString &requestedScheme,
                      bool allowDefaultFamilyFallback, ResolvedTheme *resolved);
    bool applyDefinition(const ThemeDefinition &definition, bool followSystem);

    // --- Theme state ---
    QString m_currentThemeId;
    QString m_currentVariantId;
    QString m_observedThemeId;
    QString m_observedThemeMode;
    bool m_followSystemTheme = false;
    ThemeColorType m_colorType = ThemeColorType::Dark;
    QString m_styleSheet;
    QString m_lyricStyleSheet;
    QHash<QString, QColor> m_semanticColors;
    std::array<QColor, static_cast<std::size_t>(ThemeToken::Count)> m_colors;

    // --- Animation ---
    QList<IAnimatable *> m_subscribers;
    bool m_animationEnabled = true;
    double m_animationTimeScale = 1;

    // --- Palette (loaded from the theme; the app pulls it) ---
    QList<QColor> m_paletteColors;
};

#endif // THEMEMANAGER_H
