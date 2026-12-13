#include "GhostNoteLayer.h"

#include <algorithm>

namespace {
    // Keep a margin to reuse the geometry while scrolling across the clip.
    constexpr double horizontalMarginInViews = 0.25;
    constexpr double verticalMarginInViews = 0.25;
} // namespace

void GhostNoteLayer::markDirty() {
    m_dirty = true;
}

const QVector<EditorRhiBar> &GhostNoteLayer::ensureUpToDate(
    const GhostNoteSource *source, const double clipStart, const double xAtZeroTick,
    const double pixelsPerTick, const double rowHeight, const double dpr, const double localStart,
    const double localEnd, const double sceneTop, const double sceneBottom) {
    const auto enabled = source && source->enabled();
    if (!m_dirty && enabled == m_enabled && m_dpr == dpr && m_pixelsPerTick == pixelsPerTick &&
        m_rowHeight == rowHeight && m_clipStart == clipStart && m_xAtZeroTick == xAtZeroTick &&
        localStart >= m_fromTick && localEnd <= m_toTick && sceneTop >= m_bandTop &&
        sceneBottom <= m_bandBottom)
        return m_bars;

    const auto viewTicks = std::max(0.0, localEnd - localStart);
    const auto viewHeight = std::max(0.0, sceneBottom - sceneTop);
    rebuild(source, clipStart, xAtZeroTick, pixelsPerTick, rowHeight, dpr,
            localStart - viewTicks * horizontalMarginInViews,
            localEnd + viewTicks * horizontalMarginInViews,
            sceneTop - viewHeight * verticalMarginInViews,
            sceneBottom + viewHeight * verticalMarginInViews);
    return m_bars;
}

void GhostNoteLayer::rebuild(const GhostNoteSource *source, const double clipStart,
                             const double xAtZeroTick, const double pixelsPerTick,
                             const double rowHeight, const double dpr, const double from,
                             const double to, const double bandTop, const double bandBottom) {
    m_dirty = false;
    ++m_generation;
    m_enabled = source && source->enabled();
    m_dpr = dpr;
    m_pixelsPerTick = pixelsPerTick;
    m_rowHeight = rowHeight;
    m_clipStart = clipStart;
    m_xAtZeroTick = xAtZeroTick;
    m_fromTick = from;
    m_toTick = to;
    m_bandTop = bandTop;
    m_bandBottom = bandBottom;
    m_bars.clear();
    if (!m_enabled)
        return;
    const auto &ghosts = source->notes();
    if (ghosts.isEmpty())
        return;

    const auto barHeight =
        std::max(GhostNoteStyle::minHeight, rowHeight * GhostNoteStyle::heightRatio);
    // Notes have length, so one starting left of the window can still reach into it.
    // Begin the scan at from + clipStart - maxLength.
    const auto scanFrom = from + clipStart - source->maxLength();
    const auto first = std::lower_bound(
        ghosts.begin(), ghosts.end(), scanFrom,
        [](const GhostNote &note, const double tick) { return note.globalStart < tick; });

    const GhostNoteStyle::ColorTable fillColors;
    for (auto it = first; it != ghosts.end(); ++it) {
        const auto ghostStart = it->globalStart - clipStart;
        if (ghostStart > to)
            break; // the list is sorted by globalStart
        if (ghostStart + it->length < from)
            continue;
        const auto top = (127 - it->keyIndex) * rowHeight + (rowHeight - barHeight) * 0.5;
        if (top + barHeight < bandTop || top > bandBottom)
            continue;
        const auto left = ghostStart * pixelsPerTick + xAtZeroTick;
        const auto right = left + it->length * pixelsPerTick;
        const auto rect = GhostNoteStyle::barRect(left, right, top, barHeight);
        const auto color = fillColors.fill(it->colorIndex);
        if (!rect.isEmpty() && color.alpha())
            m_bars.append({float(rect.left() * dpr), float(rect.top() * dpr),
                           float(rect.right() * dpr), float(rect.bottom() * dpr), color.rgba64()});
    }
}
