#include "EditorStrokeRasterizer.h"
#include "EditorRasterRanges.h"

#include <QLineF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

static void drawCurvePath(QPainter &painter, const QPainterPath &path, int stripsPerWorker);

namespace {
    constexpr int maximumTileWidth = 256;
    constexpr int maximumTileHeight = 1024;
    constexpr int maximumWorkers = 16;

    struct CurveStrip {
        int left, right; // Half-open range of physical columns.
        int first, last; // Inclusive sample indices, including the overlap for joins.
    };

    std::vector<CurveStrip> curveStrips(const QPainterPath &path, const QTransform &transform,
                                        const QRect &area, qreal guard) {
        // Repeated crossings of the same scanlines are expensive to antialias. Bound
        // the vertical travel per strip, without breaking up flat or sparse spans.
        constexpr int travelLimit = 768;
        constexpr int minimumWidth = 12;
        const auto scale = transform.m11();
        std::vector<CurveStrip> strips;
        auto left = area.left();
        int first = 0;
        qreal travel = 0;
        for (int i = 1; i < path.elementCount(); ++i) {
            const auto p = path.elementAt(i);
            const auto previous = path.elementAt(i - 1);
            if (!p.isLineTo() || p.x < previous.x)
                return {};
            travel += std::abs(p.y - previous.y);
            const auto x = p.x * scale + transform.dx();
            if (travel * scale < travelLimit || x < left + minimumWidth ||
                x > area.right() + 1 - minimumWidth)
                continue;

            const auto right = qCeil(x);
            const auto boundary = (right - transform.dx()) / scale;
            int last = i;
            while (last + 1 < path.elementCount() && path.elementAt(last).x < boundary + guard)
                ++last;
            strips.push_back({left, right, first, last});
            first = i;
            while (first > 0 && path.elementAt(first).x > boundary - guard)
                --first;
            left = right;
            travel = 0;
        }
        if (!strips.empty())
            strips.push_back({left, area.right() + 1, first, path.elementCount() - 1});
        return strips;
    }

    QPainterPath curveSection(const QPainterPath &path, const CurveStrip &strip, bool fill) {
        QPainterPath part;
        part.reserve(strip.last - strip.first + 3);
        const auto start = path.elementAt(strip.first);
        const auto base = path.elementAt(0).y;
        if (fill && strip.first > 0) {
            part.moveTo(start.x, base);
            part.lineTo(start);
        } else {
            part.moveTo(start);
        }
        for (int i = strip.first + 1; i <= strip.last; ++i)
            part.lineTo(path.elementAt(i));
        if (fill && strip.last + 1 < path.elementCount())
            part.lineTo(path.elementAt(strip.last).x, base);
        return part;
    }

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
            // Tiles already run in parallel. Only split especially dense tiles again.
            constexpr int stripsPerWorker = 12;
            drawCurvePath(painter, path, stripsPerWorker);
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

void drawEditorCurvePath(QPainter &painter, const QPainterPath &path) {
    // A full-width curve has no outer tile pass to distribute its strips.
    drawCurvePath(painter, path, 1);
}

static void drawCurvePath(QPainter &painter, const QPainterPath &path, int stripsPerWorker) {
    const auto pen = painter.pen();
    const auto fill = pen.style() == Qt::NoPen;
    const auto transform = painter.deviceTransform();
    const auto scale = transform.m11();
    const auto *image = dynamic_cast<const QImage *>(painter.device());
    // Keep dashes continuous and let the original painter handle small clipped tails.
    constexpr int minimumPoints = 32;
    constexpr int minimumArea = 16 * 1024;
    if (path.elementCount() < minimumPoints || !image || scale <= 0 ||
        transform.type() > QTransform::TxScale || scale != transform.m22() ||
        painter.opacity() != 1 || painter.compositionMode() != QPainter::CompositionMode_SourceOver ||
        (!fill && (pen.style() != Qt::SolidLine || pen.isCosmetic() ||
                   pen.joinStyle() == Qt::MiterJoin || pen.joinStyle() == Qt::SvgMiterJoin)) ||
        qint64(image->width()) * image->height() < minimumArea) {
        painter.drawPath(path);
        return;
    }

    const auto guard = fill ? 2.0 / scale : pen.widthF() + 1.0 / scale;
    const auto bounds = path.controlPointRect().adjusted(-guard, -guard, guard, guard);
    const auto area = transform.mapRect(bounds).intersected(image->rect()).toAlignedRect();
    if (area.isEmpty())
        return;
    const auto strips = curveStrips(path, transform, area, guard);
    if (strips.empty()) {
        painter.drawPath(path);
        return;
    }

    // Preserve the gradient origin and the original backdrop. Adjacent sections share
    // samples for joins, but each physical column is blended only once.
    const auto brush = painter.brush();
    const auto antialias = painter.testRenderHint(QPainter::Antialiasing);
    std::vector<QImage> layers(strips.size());
    const auto workers = std::min(maximumWorkers, int(strips.size()) / stripsPerWorker);
    paintEditorRasterRanges(int(strips.size()), workers, [&](int from, int to) {
        for (int i = from; i < to; ++i) {
            const auto &strip = strips[i];
            auto &layer = layers[i];
            layer = image->copy(strip.left, 0, strip.right - strip.left, image->height());
            if (layer.isNull())
                continue;
            layer.setDevicePixelRatio(1);
            QPainter plot(&layer);
            plot.setRenderHint(QPainter::Antialiasing, antialias);
            plot.translate(transform.dx() - strip.left, transform.dy());
            plot.scale(scale, scale);
            plot.setPen(pen);
            plot.setBrush(brush);
            plot.drawPath(curveSection(path, strip, fill));
        }
    });
    if (std::ranges::any_of(layers, &QImage::isNull)) {
        painter.drawPath(path);
        return;
    }
    painter.save();
    painter.resetTransform();
    const auto dpr = image->devicePixelRatio();
    painter.scale(1 / dpr, 1 / dpr);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    for (std::size_t i = 0; i < strips.size(); ++i)
        painter.drawImage(strips[i].left, 0, layers[i]);
    painter.restore();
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
                  rasterize(points, m_viewport, m_camera, m_dpr, pen, columnCoverage, stroke)};
    }
    return stroke.tiles;
}

void EditorStrokeRasterizer::endFrame() {
    m_strokes.resize(m_used);
}

QVector<EditorStrokeRasterizer::Tile>
    EditorStrokeRasterizer::rasterize(const QVector<QPointF> &points, const QSize &viewportSize,
                                     const QPointF &camera, qreal dpr, QPen pen,
                                     const QVector<quint8> &columnCoverage, const Stroke &previous) {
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

    const bool canReuse = pen.style() == Qt::SolidLine && previous.pen == pen &&
                          columnCoverage.isEmpty() && previous.coverage.isEmpty() &&
                          previous.points.size() == points.size();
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
        bool unchanged;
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
        // Include both guard samples so edits to adjacent joins invalidate the tile.
        const bool unchanged =
            canReuse && std::equal(first, end, previous.points.cbegin() + (first - points.cbegin()));
        columns.push_back({bounds, std::move(path), pen, tileCount, unchanged});
        tileCount += 1 + (bounds.height() - 1) / maximumTileHeight;
        visibleSegments += end - first - 1;
    }
    // Each time column keeps its own joins, dash phase and ordered vertical tiles.
    // Short outlines can finish before dispatching a worker would pay off.
    constexpr int segmentsPerPart = 96;
    const auto parts = int(std::min<qsizetype>(maximumWorkers, visibleSegments / segmentsPerPart));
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
                // A moved endpoint can shift the grid even if these samples are unchanged.
                if (column.unchanged && index < previous.tiles.size()) {
                    const auto &old = previous.tiles.at(index);
                    if (old.viewportOrigin == tile.topLeft() && old.mask.size() == tile.size()) {
                        output[index++] = old;
                        continue;
                    }
                }
                output[index++] = {tile.topLeft(),
                                   paintTile(tile, column.path, column.pen, dpr, columnCoverage)};
            }
        }
    });
    tiles.removeIf([](const Tile &tile) { return tile.mask.isNull(); });
    return tiles;
}
