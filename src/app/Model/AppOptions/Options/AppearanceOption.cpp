#include "AppearanceOption.h"
#include "GraphicsBackend.h"

void AppearanceOption::load(const QJsonObject &object) {
    if (object.contains(useNativeFrameKey))
        useNativeFrame = object.value(useNativeFrameKey).toBool();
    graphicsBackend = GraphicsBackends::fromId(object.value(graphicsBackendKey).toString())
                          .value_or(AppOptionsGlobal::GraphicsBackend::Automatic);
    // Animation defaults to enabled; accept only a real bool so that legacy
    // string values ("full"/"decreased"/"none") never disable animations.
    if (object.value(animationEnabledKey).isBool())
        animationEnabled = object.value(animationEnabledKey).toBool();
    if (object.contains(animationTimeScaleKey))
        animationTimeScale = object.value(animationTimeScaleKey).toDouble();
    const bool hasThemeMode = object.contains(themeModeKey);
    if (object.contains(themeIdKey)) {
        const auto saved = object.value(themeIdKey).toString().trimmed();
        // Before theme families, system/light/dark were stored in themeId.
        // Move that preference to themeMode when upgrading an old config.
        const bool legacyPreference =
            !hasThemeMode && (saved == QStringLiteral("system") ||
                              saved == QStringLiteral("light") || saved == QStringLiteral("dark"));
        if (legacyPreference) {
            themeId = QStringLiteral("lite");
            themeMode = saved;
        } else if (!saved.isEmpty() && !saved.contains(QLatin1Char('/')) &&
                   !saved.contains(QLatin1Char('\\')) && saved != QStringLiteral(".") &&
                   saved != QStringLiteral("..")) {
            themeId = saved;
        }
    }
    if (hasThemeMode) {
        const auto savedMode = object.value(themeModeKey).toString().trimmed();
        if (savedMode == QStringLiteral("system") || savedMode == QStringLiteral("light") ||
            savedMode == QStringLiteral("dark"))
            themeMode = savedMode;
    }
    if (object.contains(uiFontFamilyKey))
        uiFontFamily = object.value(uiFontFamilyKey).toString().trimmed();
    if (object.value(showGhostNotesKey).isBool())
        showGhostNotes = object.value(showGhostNotesKey).toBool();
    autoPageTurnAnimation =
        autoPageTurnAnimationFromId(object.value(autoPageTurnAnimationKey).toString(),
                                    autoPageTurnAnimation);
    if (object.value(autoPageTurnRatioPercentKey).isDouble()) {
        const int ratio = object.value(autoPageTurnRatioPercentKey).toInt(-1);
        if (ratio == 80 || ratio == 90 || ratio == 100)
            autoPageTurnRatioPercent = ratio;
    }
    if (object.value(showTempoLaneKey).isBool())
        showTempoLane = object.value(showTempoLaneKey).toBool();
    if (object.value(showTimeSignatureLaneKey).isBool())
        showTimeSignatureLane = object.value(showTimeSignatureLaneKey).toBool();
    if (object.value(showTimeLaneKey).isBool())
        showTimeLane = object.value(showTimeLaneKey).toBool();
    timecodeFormat =
        timecodeFormatFromId(object.value(timecodeFormatKey).toString(), timecodeFormat);
}

void AppearanceOption::save(QJsonObject &object) {
    object.insert(useNativeFrameKey, useNativeFrame);
    object.insert(graphicsBackendKey, GraphicsBackends::id(graphicsBackend));
    object.insert(animationEnabledKey, animationEnabled);
    object.insert(animationTimeScaleKey, animationTimeScale);
    object.insert(themeIdKey, themeId);
    object.insert(themeModeKey, themeMode);
    object.insert(uiFontFamilyKey, uiFontFamily);
    object.insert(showGhostNotesKey, showGhostNotes);
    object.insert(autoPageTurnAnimationKey, autoPageTurnAnimationId(autoPageTurnAnimation));
    object.insert(autoPageTurnRatioPercentKey, autoPageTurnRatioPercent);
    object.insert(showTempoLaneKey, showTempoLane);
    object.insert(showTimeSignatureLaneKey, showTimeSignatureLane);
    object.insert(showTimeLaneKey, showTimeLane);
    object.insert(timecodeFormatKey, timecodeFormatId(timecodeFormat));
}

QString AppearanceOption::timecodeFormatId(const TimecodeFormat format) {
    switch (format) {
        case TimecodeFormat::Time:
            return QStringLiteral("time");
        case TimecodeFormat::Both:
            return QStringLiteral("both");
        case TimecodeFormat::BarBeatTick:
            break;
    }
    return QStringLiteral("barBeatTick");
}

AppearanceOption::TimecodeFormat
    AppearanceOption::timecodeFormatFromId(const QString &id, const TimecodeFormat fallback) {
    if (id == QStringLiteral("time"))
        return TimecodeFormat::Time;
    if (id == QStringLiteral("both"))
        return TimecodeFormat::Both;
    if (id == QStringLiteral("barBeatTick"))
        return TimecodeFormat::BarBeatTick;
    return fallback;
}

QString AppearanceOption::autoPageTurnAnimationId(
    const AppOptionsGlobal::AutoPageTurnAnimation animation) {
    switch (animation) {
        case AppOptionsGlobal::AutoPageTurnAnimation::Flip:
            return QStringLiteral("flip");
        case AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll:
            return QStringLiteral("flipAndScroll");
        case AppOptionsGlobal::AutoPageTurnAnimation::Instant:
            break;
    }
    return QStringLiteral("instant");
}

AppOptionsGlobal::AutoPageTurnAnimation AppearanceOption::autoPageTurnAnimationFromId(
    const QString &id, const AppOptionsGlobal::AutoPageTurnAnimation fallback) {
    if (id == QStringLiteral("instant"))
        return AppOptionsGlobal::AutoPageTurnAnimation::Instant;
    if (id == QStringLiteral("flip"))
        return AppOptionsGlobal::AutoPageTurnAnimation::Flip;
    if (id == QStringLiteral("flipAndScroll"))
        return AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll;
    return fallback;
}
