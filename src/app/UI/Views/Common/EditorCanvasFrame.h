#ifndef EDITORCANVASFRAME_H
#define EDITORCANVASFRAME_H

#include "EditorRhiGeometry.h"

#include <QColor>
#include <QImage>
#include <QVector>

struct EditorRhiTextVertex {
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 0.0f;
};

struct EditorRhiTextureBatch {
    int pageId = 0;
    quint64 generation = 0;
    QImage image;
    QVector<EditorRhiTextVertex> vertices;
};

struct EditorRhiTextureDrawSpan {
    int pageId = -1;
    qsizetype vertexOffset = 0;
    qsizetype vertexCount = 0;
    QColor color;

    [[nodiscard]] bool isValid() const {
        return pageId != -1 && vertexOffset >= 0 && vertexCount > 0;
    }
};

struct EditorRhiDrawCommand {
    enum class Type { Solid, Texture, RoundedRect, Bars, Overlay };

    Type type = Type::Solid;
    int pageId = -1;
    qsizetype vertexOffset = 0;
    qsizetype vertexCount = 0;
    QColor color;
};

struct EditorRhiDrawList {
    void clear() {
        commands.clear();
        committedSolidVertexCount = 0;
    }

    void appendTexture(const EditorRhiTextureDrawSpan &span, const qsizetype solidVertexCount) {
        if (span.isValid())
            appendBatch({EditorRhiDrawCommand::Type::Texture, span.pageId, span.vertexOffset,
                         span.vertexCount, span.color},
                        solidVertexCount);
    }

    void finish(const qsizetype solidVertexCount) {
        appendPendingSolid(solidVertexCount);
    }

    // Reserve the overlay's place even when it currently has no visible vertices.
    void appendOverlay(qsizetype solidVertexCount) {
        appendPendingSolid(solidVertexCount);
        commands.append({EditorRhiDrawCommand::Type::Overlay});
    }

    // The retained bar layer is a single batch between the grid and editable notes.
    void appendBars(qsizetype count, qsizetype solidVertexCount) {
        if (count > 0)
            appendBatch({EditorRhiDrawCommand::Type::Bars, -1, 0, count * 6}, solidVertexCount);
    }

    void appendRoundedRect(qsizetype offset, qsizetype count, qsizetype solidVertexCount) {
        if (count > 0)
            appendBatch({EditorRhiDrawCommand::Type::RoundedRect, -1, offset, count},
                        solidVertexCount);
    }

    QVector<EditorRhiDrawCommand> commands;

private:
    void appendBatch(const EditorRhiDrawCommand &command, qsizetype solidVertexCount) {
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
        commands.append({EditorRhiDrawCommand::Type::Solid, -1, committedSolidVertexCount, count});
        committedSolidVertexCount = solidVertexCount;
    }

    qsizetype committedSolidVertexCount = 0;
};

struct EditorRhiFrameData {
    QColor clearColor = Qt::black;
    QPointF physicalCameraOffset;
    QVector<EditorRhiSolidVertex> solidVertices;
    QVector<EditorRhiSolidVertex> overlayVertices;
    QVector<EditorRhiBar> bars;
    quint64 barGeneration = 0;
    QVector<EditorRoundedRectVertex> roundedRects;
    QVector<EditorRhiTextureBatch> textureBatches;
    EditorRhiDrawList drawList;
};

#endif // EDITORCANVASFRAME_H
