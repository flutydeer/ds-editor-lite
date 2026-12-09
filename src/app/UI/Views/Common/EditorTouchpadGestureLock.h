#pragma once

#include <QPointF>

// Turns the cumulative transform of a two-finger gesture into the event stream the
// wheel controller consumes.
//
// A gesture is either a scroll or a zoom, never both. The first frame whose scale
// change clears the dead zone pins the gesture as a zoom for the rest of its life,
// and translation is dropped from then on. Windows reports translation and scale
// together, so without this latch the content slides under the fingers while they
// pinch and the zoom anchor drifts. Browsers latch the same way, and there the
// pinch is terminal: a scrolling gesture may still become a zoom, never the
// reverse.
namespace EditorTouchpadGestureLock {

    // Cumulative transform since the gesture began. Translation is in the units the
    // source reports, which for a precision touchpad are himetric (0.01 mm).
    struct Frame {
        double translationX = 0.0;
        double translationY = 0.0;
        double scale = 1.0;
        bool inertia = false;
    };

    // What one frame produced. Pan is a translation delta in the same units as Frame,
    // zoom is a ratio, and the flags frame the event stream the controller expects.
    struct Step {
        QPointF pan;
        double zoom = 1.0;
        bool beginScroll = false;
        bool endScroll = false;
        bool beginZoom = false;
        bool endZoom = false;
        bool inertia = false;
    };

    // Scale changes below this are noise rather than intent. Frames under the
    // threshold accumulate, so a slow pinch is delayed instead of lost.
    inline constexpr double kScaleStep = 0.002;

    // Translation below this stays a hold instead of becoming a scroll, which keeps
    // contact noise from nudging the view. The threshold applies to the distance
    // travelled since the gesture started, not to one frame: the platform reports a
    // cumulative transform, and a slow pan whose frames each move less than this
    // still scrolls once their total crosses it. One himetric unit is 0.01 mm.
    inline constexpr double kPanSlop = 12.0;

    // What the gesture has committed to. A gesture starts undecided and stays
    // that way until it produces either travel or scale.
    enum class Modality { None, Scroll, Zoom };

    class Lock {
    public:
        void begin();
        Step update(const Frame &frame);
        Step finish();

        Modality modality() const {
            return m_modality;
        }

    private:
        Modality m_modality = Modality::None;
        Frame m_last;
        // Travel held back under the initial slop, waiting for the gesture to
        // commit to scrolling.
        QPointF m_pendingPan;
        double m_pendingScale = 1.0;
    };

} // namespace EditorTouchpadGestureLock
