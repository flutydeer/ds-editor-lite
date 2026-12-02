#include "EditorStrokeRasterizer.h"

#include <QLineF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <utility>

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

QVector<EditorStrokeRasterizer::Tile>
    EditorStrokeRasterizer::render(const QVector<QPointF> &points, const QSize &viewportSize,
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
    QVector<Tile> tiles;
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
        const int endY = qCeil(bottom);
        for (int y = qFloor(top); y < endY; y += maximumTileHeight) {
            const QRect tile(left, y, x - left, std::min(maximumTileHeight, endY - y));
            auto mask = paintTile(tile, path, pen, dpr, columnCoverage);
            if (!mask.isNull())
                tiles.append({tile.topLeft(), std::move(mask)});
        }
    }
    return tiles;
}
