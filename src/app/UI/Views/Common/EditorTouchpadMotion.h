#ifndef EDITORTOUCHPADMOTION_H
#define EDITORTOUCHPADMOTION_H

#include <QPointF>

#include <optional>

// Measures navigation motion from a precision touchpad's two-contact frames.
//
// Platforms report the pad contacts in surface units, which Windows calls
// himetric: one unit is 0.01 mm of pad surface. A span change between the two
// contacts is a ratio and therefore unit free, while centroid travel has to be
// scaled into logical pixels, which is what kPixelsPerContactUnit does.
//
// Keeping the arithmetic free of platform headers is what makes it testable
// without hardware; the platform source feeds it raw frames.
class EditorTouchpadMotion {
public:
    struct Delta {
        // Centroid travel since the previous frame, in logical pixels, in the
        // direction the content should move.
        QPointF pan;
        // Span ratio since the previous frame. 1.0 means unchanged.
        double zoom = 1.0;
    };

    // One unit is 0.01 mm. At 0.08 a millimetre of finger travel pans about
    // eight logical pixels, which tracks a stock touchpad scroll.
    static constexpr double kPixelsPerContactUnit = 0.08;
    // Spans below this (2 mm) make the ratio mostly noise.
    static constexpr double kMinSpanUnits = 200.0;

    // Deltas for one frame, or nothing for the frame that establishes the
    // reference and for a frame whose span is too small to measure.
    [[nodiscard]] std::optional<Delta> update(const QPointF &first, const QPointF &second);
    // Forget the reference, for the start of a new stroke.
    void reset();

private:
    bool m_hasReference = false;
    QPointF m_centroid;
    double m_span = 0.0;
};

#endif // EDITORTOUCHPADMOTION_H
