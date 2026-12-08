#pragma once

#include <QPointF>

#include <array>
#include <optional>

// Turns the two contacts of one precision touchpad frame into viewport motion.
//
// The pad reports each contact's position on its own surface, so the centroid of
// the two contacts drives panning and the distance between them drives zooming.
// Both carry a few percent of frame to frame jitter: a two-finger pan that moves
// the centroid by hundreds of units still wobbles the distance between the
// contacts by around two percent, in alternating directions, every frame. Using
// the raw ratio therefore turns a pan into constant zooming.
//
// So a stroke is classified before any zoom is emitted. Zoom requires the change
// in contact distance to be both dominant over the travel of the centroid and
// monotonic across a short window, because jitter reverses sign every few frames
// while a pinch does not. Panning needs no such gate: it applies on every frame,
// which keeps it immediate.
//
// Samples come one per frame. A frame that arrives twice is ignored, because the
// platform sends one pointer message per contact and each of them carries the
// whole frame.
class EditorTouchpadMotion {
public:
    struct Delta {
        QPointF pan;
        double zoom = 1.0;
    };

    // Logical pixels per 0.01 mm of centroid travel on the pad surface.
    static constexpr double kPixelsPerContactUnit = 0.08;
    // Contact distances below this are too short to measure a ratio from.
    static constexpr double kMinSpanUnits = 200.0;
    // Samples compared when classifying, the minimum share of the contact
    // distance that has to change, how far that change has to outweigh the
    // centroid travel, and how many of the samples have to agree on direction.
    static constexpr int kClassificationFrames = 5;
    static constexpr double kZoomScoreMinimum = 0.015;
    static constexpr double kZoomScoreDominance = 1.5;
    static constexpr int kConsistentDeltas = 3;
    // A zoom step smaller than this is jitter rather than intent.
    static constexpr double kZoomDeadZone = 0.002;
    static constexpr double kMaxZoomStep = 1.08;

    [[nodiscard]] std::optional<Delta> update(const QPointF &first, const QPointF &second);
    void reset();

private:
    struct Sample {
        QPointF centroid;
        double span = 0.0;
    };

    void push(const Sample &sample);
    [[nodiscard]] bool classifiesAsPinch() const;

    bool m_hasReference = false;
    // Newest sample last. Only the newest kClassificationFrames entries matter.
    std::array<Sample, kClassificationFrames> m_history{};
    int m_count = 0;
    bool m_pinch = false;
    double m_zoomReference = 0.0;
};
