#include "AutoPageTurnAnimator.h"

#include "EditorViewportController.h"

#include <QPointF>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace {
    constexpr qint64 userResumeDelayNs = 2'000'000'000;
    // A return from far outside the viewport gets proportionally more time,
    // capped so it cannot turn into a multi-second animation.
    constexpr double maxRecoveryDurationScale = 5.0;

    double smootherstep(const double u) {
        const double u3 = u * u * u;
        return u3 * (u * (u * 6.0 - 15.0) + 10.0);
    }

    // Visual playback ticks are derived from a quantized clock and can move
    // back by a few ticks around a delayed frame. That is jitter, not a seek.
    double backwardJitterTolerance(const double width, const double velocity) {
        return std::max({width * 0.002, velocity * 0.025, 8.0});
    }
}

AutoPageTurnAnimator::AutoPageTurnAnimator(EditorViewportController *viewport, Clock clock)
    : m_viewport(viewport), m_clock(std::move(clock)) {
    initializeAnimation();
}

qint64 AutoPageTurnAnimator::nowNs() const {
    if (m_clock)
        return m_clock();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void AutoPageTurnAnimator::setActive(const bool active) {
    if (m_active == active)
        return;
    m_active = active;
    reset();
    m_activated = active;
}

void AutoPageTurnAnimator::setMode(const AppOptionsGlobal::AutoPageTurnAnimation mode) {
    if (m_mode == mode)
        return;
    // A flip already in flight keeps the trajectory it started with. Changing
    // the preference must not strand the viewport part-way through that turn.
    m_mode = mode;
}

void AutoPageTurnAnimator::setRatioPercent(const int percent) {
    const int next = percent == 80 || percent == 90 || percent == 100 ? percent : 100;
    if (m_ratioPercent == next)
        return;
    m_ratioPercent = next;
}

void AutoPageTurnAnimator::reset() {
    m_fast = {};
    m_hasSample = false;
    m_hasVelocity = false;
    m_lastTick = 0.0;
    m_lastNowNs = 0;
    m_playbackVelocity = 0.0;
    m_suppressed = false;
    m_velocitySamples.clear();
    m_navigationHold = NavigationHold::None;
    m_cooldownDeadlineNs = 0;
    m_recovering = false;
    m_seenHorizontalRevision = m_viewport ? m_viewport->horizontalRevision() : 0;
}

bool AutoPageTurnAnimator::isFastFlipping() const {
    return m_fast.active;
}

AppOptionsGlobal::AutoPageTurnAnimation AutoPageTurnAnimator::mode() const {
    return m_mode;
}

int AutoPageTurnAnimator::ratioPercent() const {
    return m_ratioPercent;
}

void AutoPageTurnAnimator::afterSetAnimationEnabled(const bool) {
}

void AutoPageTurnAnimator::afterSetTimeScale(const double) {
}

int AutoPageTurnAnimator::effectiveDurationMs() const {
    return getEffectiveAnimationTime(AutoPageTurnUtils::flipDurationMs);
}

double AutoPageTurnAnimator::widthTicks() const {
    if (!m_viewport)
        return 0.0;
    return m_viewport->endTick() - m_viewport->startTick();
}

double AutoPageTurnAnimator::triggerFraction() const {
    return static_cast<double>(m_ratioPercent) / 100.0;
}

void AutoPageTurnAnimator::beginSample(const double tick, const qint64 nowNs, const bool playing) {
    m_hasSample = true;
    m_lastTick = tick;
    m_lastNowNs = nowNs;
    if (!playing) {
        m_hasVelocity = false;
        m_velocitySamples.clear();
    }
}

void AutoPageTurnAnimator::hardJump(const double targetTick, const double tick) {
    if (!m_viewport)
        return;
    m_viewport->setStartTickPrecise(targetTick);
    const double width = widthTicks();
    if (width > 0.0) {
        const double q = (tick - m_viewport->startTick()) / width;
        m_suppressed = q >= triggerFraction() - 1e-9;
    }
}

void AutoPageTurnAnimator::discardFastFlip() {
    m_fast = {};
}

void AutoPageTurnAnimator::yieldToUser(const quint64 revision) {
    m_fast = {};
    m_hasSample = false;
    m_hasVelocity = false;
    m_velocitySamples.clear();
    m_suppressed = false;
    m_navigationHold = NavigationHold::User;
    m_cooldownDeadlineNs = 0;
    m_recovering = false;
    m_seenHorizontalRevision = revision;
    m_activated = false;
}

void AutoPageTurnAnimator::beginCooldown(const qint64 nowNs) {
    m_navigationHold = NavigationHold::Cooldown;
    m_cooldownDeadlineNs = nowNs + userResumeDelayNs;
}

void AutoPageTurnAnimator::resumeFromViewport(const double tick, const qint64 nowNs,
                                              const bool playing) {
    m_fast = {};
    m_hasVelocity = false;
    m_velocitySamples.clear();
    m_suppressed = false;
    m_navigationHold = NavigationHold::None;
    m_cooldownDeadlineNs = 0;
    m_recovering = false;
    const double width = widthTicks();
    if (width <= 0.0) {
        m_hasSample = false;
        return;
    }
    const double q = (tick - m_viewport->startTick()) / width;
    if (!playing) {
        m_hasSample = true;
        m_lastTick = tick;
        m_lastNowNs = nowNs;
        return;
    }
    if (m_mode == AppOptionsGlobal::AutoPageTurnAnimation::Instant || effectiveDurationMs() <= 0) {
        const double landing = m_mode == AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll
                                   ? AutoPageTurnUtils::flipLandingFraction
                                   : 0.0;
        const bool needsTurn = q < 0.0 || q > 1.0 || q >= triggerFraction() - 1e-9;
        if (needsTurn)
            hardJump(tick - landing * width, tick);
        m_hasSample = true;
        m_lastTick = tick;
        m_lastNowNs = nowNs;
        return;
    }

    // Start a fresh velocity window from the viewport the user left behind.
    // A position outside the viewport enters recovery instead of waiting for
    // the user to bring the playhead back manually.
    m_hasSample = true;
    m_lastTick = tick;
    m_lastNowNs = nowNs;
    m_recovering = q < 0.0 || q > 1.0;
}

void AutoPageTurnAnimator::startFastFlip(const double tick, const double width,
                                         const double velocity, const qint64 nowNs) {
    if (!m_viewport || width <= 0.0 || !std::isfinite(velocity) || velocity <= 0.0)
        return;
    const double startFraction = (tick - m_viewport->startTick()) / width;
    const double landing = m_mode == AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll
                               ? AutoPageTurnUtils::flipLandingFraction
                               : 0.0;
    int duration = effectiveDurationMs();
    if (duration <= 0)
        return;
    if (startFraction < 0.0 || startFraction > 1.0) {
        const double pages = std::abs(startFraction - landing);
        duration = static_cast<int>(
            std::lround(duration * std::clamp(pages, 1.0, maxRecoveryDurationScale)));
    }
    m_viewport->stopAnimation();

    m_fast.active = true;
    m_fast.paused = false;
    m_fast.startNs = nowNs;
    m_fast.durationMs = duration;
    m_fast.startFraction = startFraction;
    m_fast.landingFraction = landing;
    m_fast.followFraction = m_mode == AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll
                                ? AutoPageTurnUtils::slowScrollFraction
                                : 0.0;
    m_fast.playbackVelocity = velocity;
    m_fast.widthTicks = width;
    m_velocitySamples.clear();
}

void AutoPageTurnAnimator::applyFastFlip(const double tick, const qint64 nowNs) {
    if (!m_viewport || !m_fast.active)
        return;
    const double elapsedMs = static_cast<double>(nowNs - m_fast.startNs) / 1000000.0;
    const double u = std::clamp(elapsedMs / std::max(1, m_fast.durationMs), 0.0, 1.0);
    const double seconds = static_cast<double>(m_fast.durationMs) / 1000.0;
    const double advance = m_fast.playbackVelocity * seconds;
    const double displacement =
        (m_fast.startFraction - m_fast.landingFraction) * m_fast.widthTicks + advance;
    const double slowAdvance = m_fast.followFraction * advance;
    // Blend from the ongoing slow drift into the fast return with matching
    // velocity and acceleration at both ends of the fast phase.
    const double moved = slowAdvance * u + (displacement - slowAdvance) * smootherstep(u);
    const double q = m_fast.startFraction + (advance * u - moved) / m_fast.widthTicks;
    const double startTick = tick - q * m_fast.widthTicks;
    m_viewport->setOffsetPrecise(
        {m_viewport->tickToSceneX(startTick), m_viewport->verticalOffset()});
    if (u < 1.0)
        return;

    m_fast.active = false;
    const double width = widthTicks();
    if (width > 0.0)
        m_suppressed = (tick - m_viewport->startTick()) / width >= triggerFraction() - 1e-9;
}

void AutoPageTurnAnimator::onPlaybackPosition(const double tick, const bool playing,
                                              const bool justEnabled, const bool userNavigating) {
    if (!m_viewport)
        return;
    if (!m_active) {
        reset();
        return;
    }
    const qint64 now = nowNs();
    if (justEnabled) {
        reset();
        m_activated = false;
    }
    const quint64 revision = m_viewport->horizontalRevision();

    if (m_navigationHold == NavigationHold::User) {
        if (revision != m_seenHorizontalRevision) {
            m_seenHorizontalRevision = revision;
            return;
        }
        if (userNavigating)
            return;
        beginCooldown(now);
        return;
    }

    if (m_navigationHold == NavigationHold::Cooldown) {
        if (revision != m_seenHorizontalRevision || userNavigating) {
            yieldToUser(revision);
            if (!userNavigating)
                beginCooldown(now);
            return;
        }
        m_seenHorizontalRevision = revision;
        if (now < m_cooldownDeadlineNs || !playing)
            return;
        resumeFromViewport(tick, now, playing);
        return;
    }

    if (userNavigating || revision != m_seenHorizontalRevision) {
        yieldToUser(revision);
        if (!userNavigating)
            beginCooldown(now);
        return;
    }
    if (m_activated) {
        m_activated = false;
        resumeFromViewport(tick, now, playing);
        return;
    }

    if (m_fast.active && !playing) {
        if (m_fast.paused) {
            const double delta = tick - m_lastTick;
            const double tolerance =
                backwardJitterTolerance(m_fast.widthTicks, m_fast.playbackVelocity);
            if (delta >= -tolerance && delta <= tolerance)
                return;
            // A seek or return-to-start while paused invalidates the frozen
            // trajectory. Let the regular paused-position alignment run.
            discardFastFlip();
        } else {
            const double animationTick = std::max(tick, m_lastTick);
            applyFastFlip(animationTick, now);
            if (m_fast.active) {
                m_fast.paused = true;
                m_fast.pausedAtNs = now;
                m_lastTick = animationTick;
                m_lastNowNs = now;
                return;
            }
            beginSample(animationTick, now, false);
            return;
        }
    }
    if (m_fast.active && m_fast.paused) {
        // Resume from the exact visual progress where the pause froze the
        // trajectory. Wall time spent paused must not advance its easing.
        m_fast.startNs += std::max<qint64>(0, now - m_fast.pausedAtNs);
        m_fast.paused = false;
    }

    if (m_fast.active) {
        const double delta = tick - m_lastTick;
        const double tolerance =
            backwardJitterTolerance(m_fast.widthTicks, m_fast.playbackVelocity);
        if (delta < -tolerance || delta > m_fast.widthTicks * 0.5) {
            discardFastFlip();
        } else {
            const double animationTick = std::max(tick, m_lastTick);
            applyFastFlip(animationTick, now);
            if (m_fast.active) {
                m_lastTick = animationTick;
                m_lastNowNs = now;
                return;
            }
            beginSample(animationTick, now, playing);
            return;
        }
    }

    const double width = widthTicks();
    if (width <= 0.0) {
        reset();
        return;
    }

    if (justEnabled || !m_hasSample) {
        if (const auto target =
                AutoPageTurnUtils::nextPageStart(m_viewport->startTick(), m_viewport->endTick(),
                                                 tick, justEnabled, triggerFraction()))
            hardJump(*target, tick);
        beginSample(tick, now, playing);
        return;
    }

    if (!playing) {
        if (const auto target = AutoPageTurnUtils::nextPageStart(
                m_viewport->startTick(), m_viewport->endTick(), tick, false, triggerFraction()))
            hardJump(*target, tick);
        beginSample(tick, now, false);
        return;
    }

    const double delta = tick - m_lastTick;
    const double dtSeconds = static_cast<double>(now - m_lastNowNs) / 1000000000.0;
    const double expectedDelta = m_hasVelocity ? m_playbackVelocity * dtSeconds : 0.0;
    const double tolerance =
        backwardJitterTolerance(width, m_hasVelocity ? m_playbackVelocity : 0.0);
    const bool seek = delta < -tolerance ||
                      (m_hasVelocity && delta > std::max(expectedDelta * 4.0, width * 0.02)) ||
                      (!m_hasVelocity && delta > width * 0.5);
    if (seek) {
        if (const auto target = AutoPageTurnUtils::nextPageStart(
                m_viewport->startTick(), m_viewport->endTick(), tick, false, triggerFraction()))
            hardJump(*target, tick);
        m_hasVelocity = false;
        m_velocitySamples.clear();
        beginSample(tick, now, true);
        return;
    }

    if (dtSeconds > 1e-7 && delta > 0.0) {
        if (!m_velocitySamples.empty() && now < m_velocitySamples.back().nowNs)
            m_velocitySamples.clear();
        m_velocitySamples.push_back({now, tick});
        constexpr qint64 velocityWindowNs = 250'000'000;
        while (m_velocitySamples.size() > 2 &&
               now - m_velocitySamples.front().nowNs > velocityWindowNs)
            m_velocitySamples.pop_front();
        const auto &first = m_velocitySamples.front();
        const double sampledSeconds = static_cast<double>(now - first.nowNs) / 1000000000.0;
        if (sampledSeconds > 1e-7) {
            const double velocity = (tick - first.tick) / sampledSeconds;
            if (std::isfinite(velocity) && velocity > 0.0) {
                // Frame timestamps carry a little quantization noise, so use
                // the slope across a short window instead of the last delta.
                m_playbackVelocity = velocity;
                m_hasVelocity = true;
            }
        }
    }

    const double currentWidth = widthTicks();
    const double q = currentWidth > 0.0 ? (tick - m_viewport->startTick()) / currentWidth : 0.0;
    if (m_recovering) {
        if (!m_hasVelocity) {
            m_lastTick = tick;
            m_lastNowNs = now;
            return;
        }
        if (q < 0.0 || q > 1.0 || q >= triggerFraction() - 1e-9) {
            m_recovering = false;
            startFastFlip(tick, currentWidth, m_playbackVelocity, now);
            if (m_fast.active) {
                m_lastTick = tick;
                m_lastNowNs = now;
                return;
            }
            m_recovering = true;
            m_lastTick = tick;
            m_lastNowNs = now;
            return;
        }
        m_recovering = false;
    }

    const int duration = effectiveDurationMs();
    if (m_mode == AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll && duration > 0 &&
        delta > 0.0) {
        m_viewport->setStartTickPrecise(m_viewport->startTick() +
                                        AutoPageTurnUtils::slowScrollFraction * delta);
    }

    if (q < triggerFraction() - 1e-9)
        m_suppressed = false;

    if (!m_suppressed && q >= triggerFraction() - 1e-9) {
        if (m_mode == AppOptionsGlobal::AutoPageTurnAnimation::Instant || duration <= 0) {
            if (const auto target = AutoPageTurnUtils::nextPageStart(
                    m_viewport->startTick(), m_viewport->endTick(), tick, false, triggerFraction()))
                hardJump(*target, tick);
            beginSample(tick, now, true);
            return;
        }
        if (m_hasVelocity) {
            startFastFlip(tick, currentWidth, m_playbackVelocity, now);
            if (m_fast.active) {
                m_lastTick = tick;
                m_lastNowNs = now;
                return;
            }
        }
        // A resumed viewport has no trustworthy playback rate yet. Keep
        // sampling instead of turning an interrupted return into a hard cut.
        m_hasSample = true;
        m_lastTick = tick;
        m_lastNowNs = now;
        return;
    }

    m_hasSample = true;
    m_lastTick = tick;
    m_lastNowNs = now;
}
