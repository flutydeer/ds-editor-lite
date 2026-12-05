#include "TrackClipPaintCache.h"

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <utility>

void TrackClipPaintCache::append(QVector<EditorRhiSolidVertex> &vertices, const QRectF &rect,
                                 const QPointF &rasterCamera, const QRectF &viewport,
                                 const Style &style) {
    if (rect.isEmpty())
        return;
    const auto aligned = rect.translated(-rasterCamera);
    const auto margin = style.penWidth * 0.5 + 1.0;
    const QPointF topLeft(std::floor(aligned.left() - margin),
                          std::floor(aligned.top() - margin));
    const auto corner = style.radius + margin + 1.0;
    const auto topBand = std::max(style.radius, style.titleHeight) + margin + 1.0;
    // Remove whole pixels from the flat interior. The four corners and every
    // horizontal and vertical edge keep their device-pixel phase.
    const auto extendX = std::max(0.0, std::floor(rect.width() - 2 * corner - 1.0));
    const auto extendY = std::max(0.0, std::floor(rect.height() - topBand - corner - 1.0));
    const QRectF local(aligned.topLeft() - topLeft,
                       QSizeF(rect.width() - extendX, rect.height() - extendY));
    const Key key{{local.x(), local.y(), local.width(), local.height(), style.radius,
                   style.titleHeight, style.penWidth},
                  style.body.rgba(), style.title.rgba(), style.border.rgba()};
    auto *runs = m_shapes.object(key);
    if (!runs) {
        const QSize size(qCeil(local.right() + margin), qCeil(local.bottom() + margin));
        runs = new QVector<Run>(rasterize(size, local, style));
        m_shapes.insert(key, runs);
    }
    const auto centerX = qCeil(local.left() + corner);
    const auto centerY = qCeil(local.top() + topBand);
    const auto origin = topLeft + rasterCamera;
    const auto x = [&](int at) { return origin.x() + at + (at > centerX ? extendX : 0.0); };
    const auto y = [&](int at) { return origin.y() + at + (at > centerY ? extendY : 0.0); };
    for (const auto &run : std::as_const(*runs)) {
        const QRectF target(QPointF(x(run.rect.x()), y(run.rect.y())),
                            QPointF(x(run.rect.x() + run.rect.width()),
                                    y(run.rect.y() + run.rect.height())));
        EditorRhiGeometry::appendRect(vertices, target.intersected(viewport), run.color);
    }
}

QVector<TrackClipPaintCache::Run> TrackClipPaintCache::rasterize(const QSize &size,
                                                                const QRectF &rect,
                                                                const Style &style) {
    QImage pixels(size, QImage::Format_ARGB32_Premultiplied);
    pixels.fill(Qt::transparent);
    {
        QPainter painter(&pixels);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(style.body);
        painter.drawRoundedRect(rect, style.radius, style.radius);
        if (style.titleHeight > 0.0) {
            const auto r = style.radius;
            const auto bottom = rect.top() + style.titleHeight;
            QPainterPath band;
            band.moveTo(rect.left(), bottom);
            band.lineTo(rect.right(), bottom);
            band.lineTo(rect.right(), rect.top() + r);
            band.arcTo(rect.right() - 2 * r, rect.top(), 2 * r, 2 * r, 0, 90);
            band.lineTo(rect.left() + r, rect.top());
            band.arcTo(rect.left(), rect.top(), 2 * r, 2 * r, 90, 90);
            band.closeSubpath();
            painter.setBrush(style.title);
            painter.drawPath(band);
        }
        if (style.penWidth > 0.0) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(style.border, style.penWidth));
            painter.drawRoundedRect(rect, style.radius, style.radius);
        }
    }
    QVector<Run> runs;
    QVector<int> previous(size.width(), -1), current(size.width());
    for (int y = 0; y < size.height(); ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
        const auto *above =
            y ? reinterpret_cast<const QRgb *>(pixels.constScanLine(y - 1)) : nullptr;
        current.fill(-1);
        for (int x = 0; x < size.width();) {
            const auto start = x++;
            while (x < size.width() && row[x] == row[start])
                ++x;
            if (!qAlpha(row[start]))
                continue;
            const auto last = previous[start];
            if (last >= 0 && above[start] == row[start] && runs[last].rect.width() == x - start) {
                runs[last].rect.setBottom(y);
                current[start] = last;
            } else {
                current[start] = runs.size();
                runs.append({QRect(start, y, x - start, 1),
                             QColor::fromRgba(qUnpremultiply(row[start]))});
            }
        }
        previous.swap(current);
    }
    return runs;
}
