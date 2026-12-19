#ifndef EDITORCANVASFRAME_H
#define EDITORCANVASFRAME_H

#include "EditorGeometry.h"

#include <QColor>
#include <QImage>
#include <QVector>

struct EditorTextVertex {
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 0.0f;
};

struct EditorTextureBatch {
    int pageId = 0;
    quint64 generation = 0;
    QImage image;
    QVector<EditorTextVertex> vertices;
};

struct EditorTextureDrawSpan {
    int pageId = -1;
    qsizetype vertexOffset = 0;
    qsizetype vertexCount = 0;
    QColor color;

    [[nodiscard]] bool isValid() const {
        return pageId != -1 && vertexOffset >= 0 && vertexCount > 0;
    }
};

struct EditorDrawCommand {
    enum class Type { Solid, Texture, RoundedRect, Bars, Overlay };

    Type type = Type::Solid;
    int pageId = -1;
    qsizetype vertexOffset = 0;
    qsizetype vertexCount = 0;
    QColor color;
};

struct EditorDrawList {
    void clear() {
        commands.clear();
        committedSolidVertexCount = 0;
    }

    void appendTexture(const EditorTextureDrawSpan &span, const qsizetype solidVertexCount) {
        if (span.isValid())
            appendBatch({EditorDrawCommand::Type::Texture, span.pageId, span.vertexOffset,
                         span.vertexCount, span.color},
                        solidVertexCount);
    }

    void finish(const qsizetype solidVertexCount) {
        appendPendingSolid(solidVertexCount);
    }

    // Reserve the overlay's place even when it currently has no visible vertices.
    void appendOverlay(qsizetype solidVertexCount) {
        appendPendingSolid(solidVertexCount);
        commands.append({EditorDrawCommand::Type::Overlay});
    }

    // The retained bar layer is a single batch between the grid and editable notes.
    void appendBars(qsizetype count, qsizetype solidVertexCount) {
        if (count > 0)
            appendBatch({EditorDrawCommand::Type::Bars, -1, 0, count * 6}, solidVertexCount);
    }

    void appendRoundedRect(qsizetype offset, qsizetype count, qsizetype solidVertexCount) {
        if (count > 0)
            appendBatch({EditorDrawCommand::Type::RoundedRect, -1, offset, count},
                        solidVertexCount);
    }

    QVector<EditorDrawCommand> commands;

private:
    void appendBatch(const EditorDrawCommand &command, qsizetype solidVertexCount) {
        appendPendingSolid(solidVertexCount);
        if (!commands.isEmpty()) {
            auto &last = commands.last();
            if (last.type == command.type && last.pageId == command.pageId &&
                last.color == command.color &&
                last.vertexOffset + last.vertexCount == command.vertexOffset) {
                last.vertexCount += command.vertexCount;
                return;
            }
        }
        commands.append(command);
    }

    void appendPendingSolid(const qsizetype solidVertexCount) {
        const auto count = solidVertexCount - committedSolidVertexCount;
        if (count <= 0)
            return;
        commands.append({EditorDrawCommand::Type::Solid, -1, committedSolidVertexCount, count});
        committedSolidVertexCount = solidVertexCount;
    }

    qsizetype committedSolidVertexCount = 0;
};

struct EditorCanvasFrame {
    QColor clearColor = Qt::black;
    QPointF physicalCameraOffset;
    QVector<EditorSolidVertex> solidVertices;
    QVector<EditorSolidVertex> overlayVertices;
    QVector<EditorBar> bars;
    quint64 barGeneration = 0;
    QVector<EditorRoundedRectVertex> roundedRects;
    QVector<EditorTextureBatch> textureBatches;
    EditorDrawList drawList;
};

#endif // EDITORCANVASFRAME_H
