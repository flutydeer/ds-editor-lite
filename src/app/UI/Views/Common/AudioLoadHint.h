#ifndef AUDIOLOADHINT_H
#define AUDIOLOADHINT_H

#include "Global/AppGlobal.h"

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

#include <QtGlobal>

// Geometry and timing shared by the loading indicators in the track and audio editors.
namespace AudioLoadHint {
    // Ring diameter in logical pixels, kept a little smaller than the hint line height
    inline constexpr double ringDiameter = 12.0;

    // Stroke width in logical pixels: thin enough to read as a status hint rather than as a
    // button. On a 200% display this lands on four physical pixels.
    inline constexpr double ringStrokeWidth = 2.0;

    // Gap between the ring and the text
    inline constexpr double ringTextGap = 5.0;

    // Alpha the static track behind the moving arc is drawn with
    inline constexpr double trackAlpha = 0.28;

    // The ring and text are centred together. Scale converts logical metrics to labelRect units.
    struct Layout {
        QPointF ringCenter;
        double ringRadius = 0.0;
        double textLeft = 0.0;
    };

    [[nodiscard]] Layout layout(const QRectF &labelRect, double textWidth, double scale);

    // Milliseconds since the first call. A shared clock keeps all visible rings in phase.
    [[nodiscard]] qint64 clockMs();

    // Head of the moving arc, in degrees clockwise from twelve o'clock
    [[nodiscard]] double headDegrees(qint64 elapsedMs);
    // Angular length of the moving arc
    [[nodiscard]] double sweepDegrees(qint64 elapsedMs);

    // Polyline along the middle of the stroke, from the tail to the head.
    [[nodiscard]] QVector<QPointF> arcCenterline(const QPointF &center, double radius,
                                                 qint64 elapsedMs);
    // The full circle the moving arc runs on
    [[nodiscard]] QVector<QPointF> trackCenterline(const QPointF &center, double radius);

    // Text of the hint for a clip that is not ready yet, empty when the clip needs no hint
    [[nodiscard]] QString textFor(AppGlobal::AudioClipLoadState state,
                                  const QString &errorMessage = {});

    // Colour of the hint: the clip colour, dimmed for the permanent missing state so it reads as a
    // failure notice rather than as an activity
    [[nodiscard]] QColor colorFor(AppGlobal::AudioClipLoadState state, const QColor &clipColor);
}

#endif // AUDIOLOADHINT_H
