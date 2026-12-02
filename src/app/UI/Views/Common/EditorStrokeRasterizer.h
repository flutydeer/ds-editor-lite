#ifndef EDITORSTROKERASTERIZER_H
#define EDITORSTROKERASTERIZER_H

#include <QImage>
#include <QPen>
#include <QVector>

namespace EditorStrokeRasterizer {
    struct Tile {
        QPoint viewportOrigin;
        QImage mask;
    };

    // Points are ordered along the physical time axis. Column coverage, when
    // supplied, spans the full physical viewport and is applied after stroking.
    QVector<Tile> render(const QVector<QPointF> &points, const QSize &viewportSize,
                         const QPointF &camera, qreal dpr, QPen pen,
                         const QVector<quint8> &columnCoverage = {});
}

#endif // EDITORSTROKERASTERIZER_H
