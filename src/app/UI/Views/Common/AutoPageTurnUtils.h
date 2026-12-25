#ifndef AUTOPAGETURNUTILS_H
#define AUTOPAGETURNUTILS_H

#include <optional>

class Timeline;

namespace AutoPageTurnUtils {

    inline constexpr double minimumPageDurationMs = 1000.0;
    // Share of playback speed at which the canvas drifts during page-turn scrolling.
    inline constexpr double slowScrollFraction = 1.0 / 3.0;
    // Page turn + scroll settles the playhead at this share of the viewport.
    inline constexpr double flipLandingFraction = 0.2;
    inline constexpr int flipDurationMs = 600;

    [[nodiscard]] bool isPageDurationAvailable(const Timeline &timeline, double startTick,
                                               double endTick);
    [[nodiscard]] std::optional<double> nextPageStart(double startTick, double endTick,
                                                      double playbackTick, bool justEnabled,
                                                      double pageRatio = 1.0);

} // namespace AutoPageTurnUtils

#endif // AUTOPAGETURNUTILS_H
