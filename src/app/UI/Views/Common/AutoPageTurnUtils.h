#ifndef AUTOPAGETURNUTILS_H
#define AUTOPAGETURNUTILS_H

#include <optional>

class Timeline;

namespace AutoPageTurnUtils {

    inline constexpr double minimumPageDurationMs = 1000.0;

    [[nodiscard]] bool isPageDurationAvailable(const Timeline &timeline, double startTick,
                                               double endTick);
    [[nodiscard]] std::optional<double> nextPageStart(double startTick, double endTick,
                                                      double playbackTick, bool justEnabled);

} // namespace AutoPageTurnUtils

#endif // AUTOPAGETURNUTILS_H
