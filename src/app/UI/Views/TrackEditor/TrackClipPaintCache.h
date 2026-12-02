#pragma once

#include "UI/Views/Common/EditorRhiGeometry.h"

#include <QCache>
#include <array>

class TrackClipPaintCache {
public:
    struct Style {
        QColor body;
        QColor title;
        QColor border;
        qreal radius;
        qreal titleHeight;
        qreal penWidth;
    };

    void append(QVector<EditorRhiSolidVertex> &vertices, const QRectF &rect,
                const QPointF &rasterCamera, const QRectF &viewport, const Style &style);

private:
    struct Key {
        std::array<qreal, 7> geometry;
        QRgb body, title, border;
        bool operator==(const Key &) const = default;
        friend size_t qHash(const Key &key, size_t seed = 0) {
            return qHashMulti(qHashRange(key.geometry.begin(), key.geometry.end(), seed),
                              key.body, key.title, key.border);
        }
    };
    struct Run {
        QRect rect;
        QColor color;
    };
    static QVector<Run> rasterize(const QSize &size, const QRectF &rect, const Style &style);
    QCache<Key, QVector<Run>> m_shapes{128};
};
