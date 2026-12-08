#include "EditorTouchpadMotion.h"

#include <algorithm>
#include <cmath>

std::optional<EditorTouchpadMotion::Delta> EditorTouchpadMotion::update(const QPointF &first,
                                                                        const QPointF &second) {
    const Sample sample{(first + second) / 2.0,
                        std::hypot(second.x() - first.x(), second.y() - first.y())};

    if (!m_hasReference) {
        m_hasReference = true;
        push(sample);
        m_zoomReference = sample.span;
        return std::nullopt;
    }

    const Sample previous = m_history[m_count - 1];
    if (sample.span == previous.span && sample.centroid == previous.centroid)
        return Delta{}; // the same frame delivered a second time
    push(sample);

    if (sample.span < kMinSpanUnits || previous.span < kMinSpanUnits) {
        m_zoomReference = sample.span;
        return std::nullopt;
    }

    const bool pinch = classifiesAsPinch();
    if (pinch != m_pinch) {
        m_pinch = pinch;
        // Start measuring the ratio from the frame the classification changed on,
        // otherwise the accumulated change of the whole stroke lands at once.
        m_zoomReference = sample.span;
    }

    Delta delta;
    delta.pan = (sample.centroid - previous.centroid) * kPixelsPerContactUnit;
    if (!m_pinch || m_zoomReference < kMinSpanUnits)
        return delta;

    const double zoom = sample.span / m_zoomReference;
    if (std::abs(zoom - 1.0) < kZoomDeadZone)
        return delta;
    delta.zoom = std::clamp(zoom, 1.0 / kMaxZoomStep, kMaxZoomStep);
    m_zoomReference = sample.span;
    return delta;
}

void EditorTouchpadMotion::reset() {
    m_hasReference = false;
    m_history = {};
    m_count = 0;
    m_pinch = false;
    m_zoomReference = 0.0;
}

void EditorTouchpadMotion::push(const Sample &sample) {
    if (m_count == kClassificationFrames) {
        std::shift_left(m_history.begin(), m_history.end(), 1);
        --m_count;
    }
    m_history[m_count++] = sample;
}

bool EditorTouchpadMotion::classifiesAsPinch() const {
    if (m_count < kConsistentDeltas + 1)
        return false;

    const Sample &oldest = m_history[0];
    const Sample &newest = m_history[m_count - 1];

    const double spanChange = newest.span - oldest.span;
    const double zoomScore = std::abs(spanChange) / newest.span;
    if (zoomScore < kZoomScoreMinimum)
        return false;

    const double panScore = std::hypot(newest.centroid.x() - oldest.centroid.x(),
                                       newest.centroid.y() - oldest.centroid.y()) /
                            newest.span;
    if (zoomScore < kZoomScoreDominance * panScore)
        return false;

    // Jitter reverses direction every few frames, a deliberate pinch does not:
    // count how many of the consecutive changes agree with the net change and
    // reject the stroke when more than one of them runs against it. Frames that
    // leave the distance untouched are neither, so they cannot break a pinch.
    const int direction = spanChange > 0.0 ? 1 : -1;
    int consistent = 0;
    int opposing = 0;
    for (int index = 1; index < m_count; ++index) {
        const double step = m_history[index].span - m_history[index - 1].span;
        if (step * direction > 0.0)
            ++consistent;
        else if (step * direction < 0.0)
            ++opposing;
    }
    return consistent >= kConsistentDeltas && opposing <= 1;
}
