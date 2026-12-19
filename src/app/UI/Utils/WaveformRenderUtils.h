#ifndef WAVEFORMRENDERUTILS_H
#define WAVEFORMRENDERUTILS_H

#include <QColor>
#include <QPointF>
#include <QVector>

class QPainter;

namespace WaveformRenderUtils {

    enum class Geometry { None, FilledPeaks, VerticalPeaks, Curve };

    enum class AmplitudeScale { Linear, Logarithmic };

    struct PeakPoint {
        double x;
        double yMin;
        double yMax;
    };

    struct SampledWaveform {
        Geometry geometry = Geometry::None;
        QVector<PeakPoint> peaks;
        QVector<QPointF> curve;
        QVector<QPointF> sampleDots;
        double sampleDotRadius = 0.0;
    };

    [[nodiscard]] double mapAmplitude(double value, AmplitudeScale scale);

    void renderWaveform(QPainter *painter, const QColor &color, const SampledWaveform &waveform);

} // namespace WaveformRenderUtils

#endif // WAVEFORMRENDERUTILS_H
