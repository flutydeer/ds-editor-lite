#ifndef WAVEFORMMESH_H
#define WAVEFORMMESH_H

#include "UI/Utils/WaveformRenderUtils.h"

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QVector>

struct EditorSolidVertex;

// Tessellates sampled audio into scene graph triangles for the track and audio views.
namespace WaveformMesh {
    // Sample positions are in logical scene pixels. Subtract logicalOrigin before tessellation.
    // The clip rect and the shader's camera offset are in the resulting physical coordinates.
    void append(QVector<EditorSolidVertex> &vertices,
                const WaveformRenderUtils::SampledWaveform &waveform, const QRectF &physicalRect,
                const QColor &color, double devicePixelRatio, const QPointF &physicalCameraOffset,
                const QPointF &logicalOrigin = {});
}

#endif // WAVEFORMMESH_H
