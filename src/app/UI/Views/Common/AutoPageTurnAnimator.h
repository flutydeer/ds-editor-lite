#pragma once

#include "AutoPageTurnUtils.h"
#include "Global/AppOptionsGlobal.h"

#include <lite/GUI/Animation/IAnimatable.h>

#include <QtGlobal>

#include <deque>
#include <functional>

class EditorViewportController;

// Drives automatic page turns for a horizontal timeline viewport. Playback ticks
// advance the motion, so pausing freezes it and seeking resets it with the view.
class AutoPageTurnAnimator final : public IAnimatable {
public:
    using Clock = std::function<qint64()>;

    explicit AutoPageTurnAnimator(EditorViewportController *viewport, Clock clock = {},
                                  std::function<void()> beforeJump = {});

    void setActive(bool active);
    void setMode(AppOptionsGlobal::AutoPageTurnAnimation mode);
    void setRatioPercent(int percent);
    void reset();
    void onPlaybackPosition(double tick, bool playing, bool justEnabled = false);

    [[nodiscard]] bool isFastFlipping() const;
    [[nodiscard]] AppOptionsGlobal::AutoPageTurnAnimation mode() const;
    [[nodiscard]] int ratioPercent() const;

protected:
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;

private:
    struct FastFlip {
        bool active = false;
        qint64 startNs = 0;
        int durationMs = 0;
        double startFraction = 0.0;
        double landingFraction = 0.0;
        double followFraction = 0.0;
        double playbackVelocity = 0.0;
        double widthTicks = 0.0;
        double lastAppliedOffsetX = 0.0;
    };

    struct VelocitySample {
        qint64 nowNs = 0;
        double tick = 0.0;
    };

    [[nodiscard]] qint64 nowNs() const;
    [[nodiscard]] int effectiveDurationMs() const;
    [[nodiscard]] double widthTicks() const;
    [[nodiscard]] double triggerFraction() const;

    void beginSample(double tick, qint64 nowNs, bool playing);
    void hardJump(double targetTick, double tick);
    void startFastFlip(double tick, double width, double velocity, qint64 nowNs);
    void applyFastFlip(double tick, qint64 nowNs);
    void discardFastFlip();

    EditorViewportController *m_viewport = nullptr;
    Clock m_clock;
    std::function<void()> m_beforeJump;
    bool m_active = false;
    AppOptionsGlobal::AutoPageTurnAnimation m_mode =
        AppOptionsGlobal::AutoPageTurnAnimation::Instant;
    int m_ratioPercent = 90;

    bool m_hasSample = false;
    bool m_hasVelocity = false;
    double m_lastTick = 0.0;
    qint64 m_lastNowNs = 0;
    double m_playbackVelocity = 0.0;
    bool m_suppressed = false;
    FastFlip m_fast;
    std::deque<VelocitySample> m_velocitySamples;
};
