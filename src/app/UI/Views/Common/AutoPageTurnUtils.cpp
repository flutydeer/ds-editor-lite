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
                                        const double playbackTick, const bool justEnabled,
                                        const double pageRatio) {
        if (endTick <= startTick)
            return std::nullopt;
        const auto pageLength = endTick - startTick;
        const auto ratio =
            std::isfinite(pageRatio) && pageRatio > 0.0 && pageRatio <= 1.0 ? pageRatio : 1.0;
        const auto triggerTick = startTick + pageLength * ratio;
        if (playbackTick > triggerTick) {
            const auto distantSeek = playbackTick - triggerTick > pageLength * ratio;
            return distantSeek && !justEnabled ? playbackTick : triggerTick;
        }
        if (!justEnabled && playbackTick < startTick)
            return playbackTick;
        return std::nullopt;
    }

} // namespace AutoPageTurnUtils
