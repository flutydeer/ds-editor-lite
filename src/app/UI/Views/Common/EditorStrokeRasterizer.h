#ifndef EDITORSTROKERASTERIZER_H
#define EDITORSTROKERASTERIZER_H

#include <QImage>
#include <QPen>
#include <QVector>

class QPainter;
class QPainterPath;

// The path runs left to right. A fill returns to a horizontal baseline at both ends.
void drawEditorCurvePath(QPainter &painter, const QPainterPath &path);

class EditorStrokeRasterizer {
public:
    struct Tile {
        QPoint viewportOrigin;
        QImage mask;
    };

    void beginFrame(QSize viewportSize, QPointF camera, qreal dpr);
    // Points are ordered along the physical time axis. Column coverage, when
    // supplied, spans the full physical viewport and is applied after stroking.
    const QVector<Tile> &render(const QVector<QPointF> &points, const QPen &pen,
                                const QVector<quint8> &columnCoverage = {});
    void endFrame();

private:
    struct Stroke {
        QVector<QPointF> points;
        QPen pen;
        QVector<quint8> coverage;
        QVector<Tile> tiles;
    };

    static QVector<Tile> rasterize(const QVector<QPointF> &points, const QSize &viewportSize,
                                   const QPointF &camera, qreal dpr, QPen pen,
                                   const QVector<quint8> &columnCoverage, const Stroke &previous);
    QSize m_viewport;
    QPointF m_camera;
    qreal m_dpr = 0;
    QVector<Stroke> m_strokes;
    qsizetype m_used = 0;
};

#endif // EDITORSTROKERASTERIZER_H
