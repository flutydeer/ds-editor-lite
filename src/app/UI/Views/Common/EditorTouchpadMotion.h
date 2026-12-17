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
        // Axis the pinch is scaling, empty until the contact geometry says which.
        Qt::Orientations axes;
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
    // A pinch scales along the line its contacts form. The quadrant between the
    // axes is split into three equal bands: within this many degrees of horizontal
    // the pinch scales x, within the same distance of vertical it scales y, and the
    // middle band scales both. The direction has to hold for a few frames before it
    // is accepted.
    static constexpr double kAxisBandDegrees = 30.0;
    static constexpr int kAxisAgreeFrames = 3;
    // Weight of the newest measured angle in the smoothed direction.
    static constexpr double kAxisSmoothing = 0.5;
    // Contacts closer together than this on both axes give no direction at all.
    static constexpr double kAxisMinSpanUnits = 200.0;

    [[nodiscard]] std::optional<Delta> update(const QPointF &first, const QPointF &second);
    void reset();

private:
    struct Sample {
        QPointF centroid;
        double span = 0.0;
    };

    void push(const Sample &sample);
    [[nodiscard]] bool classifiesAsPinch() const;
    void updateAxes(const QPointF &first, const QPointF &second);

    bool m_hasReference = false;
    // Newest sample last. Only the newest kClassificationFrames entries matter.
    std::array<Sample, kClassificationFrames> m_history{};
    int m_count = 0;
    bool m_pinch = false;
    double m_zoomReference = 0.0;
    // Direction of the line between the contacts, in radians from the horizontal
    // axis, and how many consecutive frames have agreed on the axis it belongs to.
    // Measuring an angle keeps the decision independent of how far apart the
    // contacts are, which is what made the ratio of the two spans unreliable: a
    // short span turns ordinary hand rotation into a large relative change, so the
    // noisy axis used to win. The decided axis belongs to the stroke, not to the
    // classification, because a pinch whose score briefly drops must not pick a
    // second axis and start scaling both.
    double m_axisAngle = 0.0;
    int m_axisAngleCount = 0;
    Qt::Orientations m_axisCandidate;
    int m_axisAgreement = 0;
    bool m_axesDecided = false;
    Qt::Orientations m_axes;
};
