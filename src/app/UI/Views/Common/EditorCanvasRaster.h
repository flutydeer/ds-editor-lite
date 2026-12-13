#pragma once

#include <QImage>

struct EditorCanvasFrame;

// Renders the canvas command list into a physical-pixel image for Qt Quick's
// software scene graph, which cannot execute custom QSGMaterial shaders.
QImage rasterizeEditorCanvas(const EditorCanvasFrame &frame, const QSize &size);
