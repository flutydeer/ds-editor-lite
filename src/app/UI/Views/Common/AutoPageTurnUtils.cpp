#include "AutoPageTurnUtils.h"

#include <lite/MusicBase/Timeline.h>

#include <cmath>

namespace AutoPageTurnUtils {

    bool isPageDurationAvailable(const Timeline &timeline, const double startTick,
                                 const double endTick) {
        if (!std::isfinite(startTick) || !std::isfinite(endTick) || endTick <= startTick)
            return false;

        const auto startMs = timeline.tickToMs(startTick);
        const auto endMs = timeline.tickToMs(endTick);
        return std::isfinite(startMs) && std::isfinite(endMs) &&
               endMs - startMs >= minimumPageDurationMs;
    }

    std::optional<double> nextPageStart(const double startTick, const double endTick,
                                        const double playbackTick, const bool justEnabled) {
        if (endTick <= startTick)
            return std::nullopt;
        if (playbackTick > endTick) {
            const auto distantSeek = playbackTick - endTick > endTick - startTick;
            return distantSeek && !justEnabled ? playbackTick : endTick;
        }
        if (!justEnabled && playbackTick < startTick)
            return playbackTick;
        return std::nullopt;
    }

} // namespace AutoPageTurnUtils
