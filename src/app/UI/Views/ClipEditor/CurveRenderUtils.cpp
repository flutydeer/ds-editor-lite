#include "CurveRenderUtils.h"

#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/Support/MathUtils.h>

#include <algorithm>
#include <cmath>
#include <ranges>

CurveRenderSamples CurveRenderUtils::sampleCurve(const DrawCurve &curve, const double startTick,
                                                 const double endTick, const double pixelsPerTick,
                                                 const double minimumPointDistance) {
    const auto &values = curve.values();
    if (values.size() < 2 || curve.step <= 0 || !std::isfinite(startTick) ||
        !std::isfinite(endTick) || !std::isfinite(pixelsPerTick) || pixelsPerTick <= 0.0)
        return {};

    const auto start = curve.localStart();
    const auto startIndex =
        start >= startTick
            ? 0
            : (MathUtils::roundDown(static_cast<int>(startTick), curve.step) - start) / curve.step;
    if (startIndex < 0 || startIndex >= values.size())
        return {};

    const auto tickAt = [&](qsizetype index) { return qint64(start) + qint64(index) * curve.step; };
    const auto points = std::views::iota(qsizetype(startIndex), values.size());
    const auto beyond = std::ranges::upper_bound(points, endTick, {}, tickAt);
    const auto last = beyond == points.end() ? values.size() - 1 : *beyond;
    CurveRenderSamples result{{startIndex}, int(last)};
    if (last == startIndex || !std::isfinite(minimumPointDistance))
        return result;

    // Samples are uniformly spaced in time. Jump across a pixel's worth of input
    // and check the original screen coordinates at the strict distance boundary.
    const auto stride =
        qsizetype(std::clamp(std::floor(minimumPointDistance / (pixelsPerTick * curve.step)), 1.0,
                             double(last - startIndex)));
    // Round each screen coordinate before subtracting. A fused multiply-subtract
    // can turn a distance of exactly one pixel into a value just above it.
    const auto screenX = [&](qsizetype i) {
        return std::fma(double(tickAt(i)), pixelsPerTick, 0.0);
    };
    for (qsizetype accepted = startIndex; accepted < last;) {
        const double x = screenX(accepted);
        const auto passes = [&](qsizetype i) { return screenX(i) - x > minimumPointDistance; };
        auto next = accepted + std::min(stride, last - accepted);
        while (next > accepted + 1 && passes(next - 1))
            --next;
        while (next <= last && !passes(next))
            ++next;
        if (next > last)
            break;
        result.pointIndices.append(int(next));
        accepted = next;
    }
    return result;
}
