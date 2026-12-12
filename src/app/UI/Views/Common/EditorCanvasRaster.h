#pragma once

#include <QImage>

struct EditorRhiFrameData;

// Renders the canvas command list into a physical-pixel image for Qt Quick's
// software scene graph, which cannot execute custom QSGMaterial shaders.
QImage rasterizeEditorCanvas(const EditorRhiFrameData &frame, const QSize &size);
