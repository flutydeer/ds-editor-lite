#pragma once

#include "UI/Views/Common/EditorCanvasFrame.h"
#include <QFontMetricsF>
#include <QImage>

class EditorGlyphAtlas;
class EditorViewportController;

struct NoteColors {
    QColor fill;
    QColor border;
    QColor foreground;
    QColor compactFill;
    [[nodiscard]] NoteColors preview() const;
    [[nodiscard]] static QColor previewColor(QColor color);
};

// Translate visible note bounds into frame geometry. The caller owns selection,
// gesture previews and layer order.
struct PianoRollNoteRenderer {
    QVector<EditorRhiSolidVertex> &vertices;
    QVector<EditorRoundedRectVertex> &roundedRects;
    EditorRhiDrawList &drawList;
    EditorGlyphAtlas &glyphAtlas;
    const EditorViewportController &viewport;
    double dpr;
    QPointF rasterCamera;
    QPointF windowPixelOrigin;
    QFont font;
    QFont pronunciationFont;
    QColor whiteKey;
    QColor blackKey;
    QFontMetricsF metrics{font};

    void appendShape(const QRectF &rect, const NoteColors &colors) const;
    void appendText(const QRectF &rect, const QString &lyric, const QString &pronunciation,
                    const NoteColors &colors, const QColor &pronunciationColor) const;
    void appendHandles(const QRectF &modelRect, const QColor &fill, const QColor &border,
                       const QColor &gripColor) const;
    void appendErrorBadges(const QList<QPointF> &positions, QImage &icon, const QColor &ink) const;
    bool compact() const;
};
