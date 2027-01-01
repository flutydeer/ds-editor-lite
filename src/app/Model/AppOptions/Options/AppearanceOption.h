#ifndef APPEARANCEOPTION_H
#define APPEARANCEOPTION_H

#include "Global/AppOptionsGlobal.h"
#include "Model/AppOptions/IOption.h"

#include <optional>

class AppearanceOption : public IOption {
public:
    // How the transport timecode renders the playhead position: the musical
    // bar:beat:tick readout, the seconds readout (m:ss.d), or both.
    enum class TimecodeFormat { BarBeatTick, Time, Both };

    explicit AppearanceOption() : IOption("appearance") {
    }

    void load(const QJsonObject &object) override;
    static void migrateLegacyTheme(QJsonObject &object);

#ifdef Q_OS_MAC
    bool useNativeFrame = true;
#else
    bool useNativeFrame = false;
#endif
    AppOptionsGlobal::GraphicsBackend graphicsBackend =
        AppOptionsGlobal::GraphicsBackend::Automatic;
    // Runtime-only override for screenshot capture. Serialization keeps useNativeFrame.
    std::optional<bool> nativeFrameOverride;

    [[nodiscard]] bool effectiveUseNativeFrame() const {
        return nativeFrameOverride.value_or(useNativeFrame);
    }

    // themeId names a theme family and themeMode selects the appearance
    // preference within that family. The theme system owns the available
    // families and resolves the actual variant. Animation is a plain on/off
    // toggle; a missing or unparseable value defaults to enabled.
    bool animationEnabled = true;
    double animationTimeScale = 1;
    QString themeId = QStringLiteral("lite");
    QString themeMode = QStringLiteral("system");
    // Empty string means the platform-default UI font (see FontManager).
    // The font setting is hot-swappable; no restart required.
    QString uiFontFamily;
    // Draw notes from other tracks in the piano roll as thin reference bars.
    bool showGhostNotes = true;
    AppOptionsGlobal::AutoPageTurnAnimation autoPageTurnAnimation =
        AppOptionsGlobal::AutoPageTurnAnimation::Instant;
    int autoPageTurnRatioPercent = 90;
    // Show the tempo / time signature lane between the piano roll ruler and
    // the note canvas. Hidden by default.
    bool showTempoLane = false;
    bool showTimeSignatureLane = false;
    // Seconds time axis in the piano roll, below its ruler. The track editor's
    // copy is a per-window menu toggle like the tempo and time signature lanes.
    // Hidden by default, so projects keep the bar/beat-only layout.
    bool showTimeLane = false;
    // Transport timecode format; the bar:beat:tick readout stays the default.
    TimecodeFormat timecodeFormat = TimecodeFormat::BarBeatTick;

    // Stable persisted ids of TimecodeFormat. Unknown ids fall back to the
    // caller's default instead of being written back verbatim.
    [[nodiscard]] static QString timecodeFormatId(TimecodeFormat format);
    [[nodiscard]] static TimecodeFormat
        timecodeFormatFromId(const QString &id,
                             TimecodeFormat fallback = TimecodeFormat::BarBeatTick);
    [[nodiscard]] static QString
        autoPageTurnAnimationId(AppOptionsGlobal::AutoPageTurnAnimation animation);
    [[nodiscard]] static AppOptionsGlobal::AutoPageTurnAnimation
        autoPageTurnAnimationFromId(const QString &id,
                                    AppOptionsGlobal::AutoPageTurnAnimation fallback =
                                        AppOptionsGlobal::AutoPageTurnAnimation::Instant);

protected:
    void save(QJsonObject &object) override;

private:
    inline static const QString useNativeFrameKey = "useNativeFrame";
    inline static const QString graphicsBackendKey = "graphicsBackend";
    inline static const QString animationEnabledKey = "animationEnabled";
    inline static const QString animationTimeScaleKey = "animationTimeScale";
    inline static const QString themeIdKey = "themeId";
    inline static const QString themeModeKey = "themeMode";
    inline static const QString uiFontFamilyKey = "uiFontFamily";
    inline static const QString showGhostNotesKey = "showGhostNotes";
    inline static const QString autoPageTurnAnimationKey = "autoPageTurnAnimation";
    inline static const QString autoPageTurnRatioPercentKey = "autoPageTurnRatioPercent";
    inline static const QString showTempoLaneKey = "showTempoLane";
    inline static const QString showTimeSignatureLaneKey = "showTimeSignatureLane";
    inline static const QString showTimeLaneKey = "showTimeLane";
    inline static const QString timecodeFormatKey = "timecodeFormat";
};

#endif // APPEARANCEOPTION_H
