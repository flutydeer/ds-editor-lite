#include "EditorStrokeRasterizer.h"
#include "EditorRasterRanges.h"

#include <QLineF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <utility>
#include <vector>

namespace {
    constexpr int maximumTileWidth = 256;
    constexpr int maximumTileHeight = 1024;

    QImage paintTile(const QRect &tile, const QPainterPath &path, const QPen &pen, qreal dpr,
                     const QVector<quint8> &coverage) {
        QImage mask(tile.size(), QImage::Format_ARGB32_Premultiplied);
        if (mask.isNull())
            return {};
        mask.fill(Qt::transparent);
        mask.setDevicePixelRatio(dpr);
        {
            QPainter painter(&mask);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.translate(-QPointF(tile.topLeft()) / dpr);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        }
        if (!coverage.isEmpty()) {
            for (int column = 0; column < tile.width(); ++column) {
                const int opacity = coverage[tile.left() + column];
                if (opacity == 255)
                    continue;
                for (int row = 0; row < mask.height(); ++row) {
                    auto *pixel = mask.scanLine(row) + 4 * column;
                    std::fill_n(pixel, 4, (pixel[3] * opacity + 127) / 255);
                }
            }
        }
        // Premultiplied white has identical alpha, red, green and blue bytes.
        // The native painter format can therefore be uploaded without a swizzle.
        mask.reinterpretAsFormat(QImage::Format_RGBA8888_Premultiplied);
        return mask;
    }
}

void EditorStrokeRasterizer::beginFrame(QSize viewportSize, QPointF camera, qreal dpr) {
    if (m_viewport != viewportSize || m_camera.x() != camera.x() || m_camera.y() != camera.y() ||
        m_dpr != dpr) {
        m_strokes.clear();
        m_viewport = viewportSize;
        m_camera = camera;
        m_dpr = dpr;
    }
    m_used = 0;
}

const QVector<EditorStrokeRasterizer::Tile> &
    EditorStrokeRasterizer::render(const QVector<QPointF> &points, const QPen &pen,
                                  const QVector<quint8> &columnCoverage) {
    // A note drag can rebuild the scene without moving a single pitch sample. Reuse
    // the white masks in draw order so their texture generations stay unchanged.
    if (m_used == m_strokes.size())
        m_strokes.emplaceBack();
    auto &stroke = m_strokes[m_used++];
    if (stroke.points != points || stroke.pen != pen || stroke.coverage != columnCoverage) {
        stroke = {points, pen, columnCoverage,
                  rasterize(points, m_viewport, m_camera, m_dpr, pen, columnCoverage)};
    }
    return stroke.tiles;
}

void EditorStrokeRasterizer::endFrame() {
    m_strokes.resize(m_used);
}

QVector<EditorStrokeRasterizer::Tile>
    EditorStrokeRasterizer::rasterize(const QVector<QPointF> &points, const QSize &viewportSize,
                                     const QPointF &camera, qreal dpr, QPen pen,
                                     const QVector<quint8> &columnCoverage) {
    if (points.size() < 2 || viewportSize.isEmpty() || dpr <= 0 || pen.widthF() <= 0 ||
        pen.style() == Qt::NoPen ||
        (!columnCoverage.isEmpty() && columnCoverage.size() != viewportSize.width()))
        return {};
    const auto miter = pen.joinStyle() == Qt::MiterJoin || pen.joinStyle() == Qt::SvgMiterJoin;
    const auto margin = (pen.widthF() * (miter ? std::max(1.0, pen.miterLimit()) : 1.0) + 0.5) * dpr;
    const auto leftEdge = std::max(0.0, points.first().x() - camera.x() - margin);
    const auto rightEdge =
        std::min(qreal(viewportSize.width()), points.last().x() - camera.x() + margin);
    if (leftEdge >= rightEdge)
        return {};

    pen.setColor(Qt::white);
    QVector<qreal> distances;
    const auto dashed = pen.style() != Qt::SolidLine;
    const auto dashOffset = pen.dashOffset();
    if (dashed) {
        distances.resize(points.size());
        for (qsizetype i = 1; i < points.size(); ++i)
            distances[i] = distances[i - 1] + QLineF(points[i - 1], points[i]).length() / dpr;
    }
    // Bound each upload to the samples crossing its time range, including the
    // adjacent segments that supply joins and caps along its outer edges.
    const auto byX = [](QPointF p, qreal x) { return p.x() < x; };
    const auto byY = [](QPointF a, QPointF b) { return a.y() < b.y(); };
    const int endX = qCeil(rightEdge);
    struct Column {
        QRect bounds;
        QPainterPath path;
        QPen pen;
        qsizetype firstTile;
    };
    std::vector<Column> columns;
    qsizetype visibleSegments = 0, tileCount = 0;
    for (int x = qFloor(leftEdge); x < endX;) {
        while (x < endX && !columnCoverage.isEmpty() && !columnCoverage[x])
            ++x;
        if (x == endX)
            break;
        const int left = x++;
        while (x < endX && x - left < maximumTileWidth &&
               (columnCoverage.isEmpty() || columnCoverage[x]))
            ++x;
        auto first = std::lower_bound(points.cbegin(), points.cend(),
                                      camera.x() + left - margin, byX);
        auto end = std::lower_bound(first, points.cend(), camera.x() + x + margin, byX);
        if (first != points.cbegin())
            --first;
        if (end != points.cend())
            ++end;
        if (end - first < 2)
            continue;
        const auto [low, high] = std::minmax_element(first, end, byY);
        const auto top = std::max(0.0, low->y() - camera.y() - margin);
        const auto bottom = std::min(qreal(viewportSize.height()), high->y() - camera.y() + margin);
        if (top >= bottom)
            continue;
        QPainterPath path;
        path.reserve(int(end - first));
        path.moveTo((*first - camera) / dpr);
        for (auto p = first + 1; p != end; ++p)
            path.lineTo((*p - camera) / dpr);
        if (dashed)
            pen.setDashOffset(dashOffset + distances[first - points.cbegin()] / pen.widthF());
        const auto bounds = QRect(left, qFloor(top), x - left, qCeil(bottom) - qFloor(top));
        columns.push_back({bounds, std::move(path), pen, tileCount});
        tileCount += 1 + (bounds.height() - 1) / maximumTileHeight;
        visibleSegments += end - first - 1;
    }
    // Each time column keeps its own joins, dash phase and ordered vertical tiles.
    // Short outlines can finish before dispatching a worker would pay off.
    constexpr int segmentsPerPart = 96;
    const auto parts = int(std::min<qsizetype>(4, visibleSegments / segmentsPerPart));
    QVector<Tile> tiles(tileCount);
    auto *output = tiles.data();
    paintEditorRasterRanges(int(columns.size()), parts, [&](int first, int end) {
        for (int i = first; i < end; ++i) {
            const auto &column = columns[i];
            const auto &area = column.bounds;
            auto index = column.firstTile;
            for (int y = area.top(); y <= area.bottom(); y += maximumTileHeight) {
                const QRect tile(area.left(), y, area.width(),
                                 std::min(maximumTileHeight, area.bottom() - y + 1));
                output[index++] = {tile.topLeft(),
                                   paintTile(tile, column.path, column.pen, dpr, columnCoverage)};
            }
        }
    });
    tiles.removeIf([](const Tile &tile) { return tile.mask.isNull(); });
    return tiles;
}
