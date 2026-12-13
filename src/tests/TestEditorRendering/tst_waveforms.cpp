#include "tst_editor_rendering.h"

#include <QtTest/QTest>
#include "UI/Utils/WaveformMesh.h"
#include "UI/Utils/WaveformRenderUtils.h"
#include "UI/Views/Common/EditorCanvasFrame.h"
#include "UI/Views/Common/EditorCanvasRaster.h"

#include <QImage>
#include <QPainter>

#include <cmath>

namespace {

    QImage paintWaveform(const WaveformRenderUtils::SampledWaveform &waveform) {
        QImage image(128, 64, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        WaveformRenderUtils::renderWaveform(&painter, Qt::white, waveform);
        return image;
    }
}

void EditorRenderingTests::amplitudeMapping() {
    const auto logarithmicQuarter =
        WaveformRenderUtils::mapAmplitude(0.25, WaveformRenderUtils::AmplitudeScale::Logarithmic);
    const auto expectedLogarithmicQuarter = std::log(1.0 + 15.0 * 0.25) / std::log(16.0);
    QVERIFY2((std::abs(WaveformRenderUtils::mapAmplitude(
                           0.25, WaveformRenderUtils::AmplitudeScale::Linear) -
                       0.25) < 1e-12),
             "linear amplitude mapping must preserve accompaniment levels");
    QVERIFY2((std::abs(logarithmicQuarter - expectedLogarithmicQuarter) < 1e-12),
             "logarithmic amplitude mapping must preserve the phoneme visual scale");
    QVERIFY2((std::abs(WaveformRenderUtils::mapAmplitude(
                           -0.25, WaveformRenderUtils::AmplitudeScale::Logarithmic) +
                       logarithmicQuarter) < 1e-12),
             "logarithmic amplitude mapping must remain symmetric");
    QVERIFY2((std::abs(WaveformRenderUtils::mapAmplitude(
                           1.0, WaveformRenderUtils::AmplitudeScale::Logarithmic) -
                       1.0) < 1e-12),
             "logarithmic amplitude mapping must preserve full scale");
}

void EditorRenderingTests::filledPeaks() {
    WaveformRenderUtils::SampledWaveform waveform;
    waveform.geometry = WaveformRenderUtils::Geometry::FilledPeaks;
    waveform.peaks = {
        {8.0,   48.0, 16.0},
        {64.0,  52.0, 12.0},
        {120.0, 48.0, 16.0},
    };
    const auto image = paintWaveform(waveform);
    QCOMPARE(image.pixelColor(32, 32), QColor(Qt::white));
    QCOMPARE(image.pixelColor(32, 8), QColor(Qt::transparent));
}

void EditorRenderingTests::verticalPeaks() {
    WaveformRenderUtils::SampledWaveform waveform;
    waveform.geometry = WaveformRenderUtils::Geometry::VerticalPeaks;
    waveform.peaks = {
        {8.0,   48.0, 16.0},
        {64.0,  52.0, 12.0},
        {120.0, 48.0, 16.0},
    };
    const auto image = paintWaveform(waveform);
    QCOMPARE(image.pixelColor(64, 32), QColor(Qt::white));
    QCOMPARE(image.pixelColor(32, 32), QColor(Qt::transparent));
}

void EditorRenderingTests::curveAndSampleDots() {
    WaveformRenderUtils::SampledWaveform waveform;
    waveform.geometry = WaveformRenderUtils::Geometry::Curve;
    waveform.curve = {
        {8.0,   32.0},
        {40.0,  12.0},
        {72.0,  52.0},
        {120.0, 24.0}
    };
    waveform.sampleDots = {
        {40.0, 12.0},
        {72.0, 52.0}
    };
    waveform.sampleDotRadius = 2.0;
    const auto image = paintWaveform(waveform);
    QVERIFY(qAlpha(image.pixel(56, 32)) > 0);
    QVERIFY(qAlpha(image.pixel(40, 10)) > 0);

    // Panning the track must move the stroke and its sample markers together.
    EditorCanvasFrame frame;
    WaveformMesh::append(frame.solidVertices, waveform, image.rect(), Qt::white, 1.0, {}, {16, 0});
    frame.drawList.finish(frame.solidVertices.size());
    const auto panned = rasterizeEditorCanvas(frame, image.size());
    QVERIFY(qRed(panned.pixel(40, 32)) > 0);
    QVERIFY(qRed(panned.pixel(24, 10)) > 0);
    QCOMPARE(panned.pixelColor(40, 12), QColor(Qt::black));
}
