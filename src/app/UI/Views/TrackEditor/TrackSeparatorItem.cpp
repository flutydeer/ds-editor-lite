#include "TrackSeparatorItem.h"

#include <QQuickWindow>
#include <QSGRectangleNode>
#include <QtMath>

TrackSeparatorItem::TrackSeparatorItem(QQuickItem *parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    connect(this, &TrackSeparatorItem::appearanceChanged, this, &QQuickItem::update);
}

void TrackSeparatorItem::setColor(const QColor &color) {
    if (m_color == color)
        return;
    m_color = color;
    emit appearanceChanged();
}

void TrackSeparatorItem::setPlacement(Placement placement) {
    if (m_placement == placement)
        return;
    m_placement = placement;
    emit appearanceChanged();
}

void TrackSeparatorItem::setRasterOrigin(const QPointF &origin) {
    if (m_rasterOrigin == origin)
        return;
    m_rasterOrigin = origin;
    emit appearanceChanged();
}

void TrackSeparatorItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged)
        update();
}

void TrackSeparatorItem::geometryChange(const QRectF &next, const QRectF &previous) {
    QQuickItem::geometryChange(next, previous);
    if (next.size() != previous.size())
        update();
}

QSGNode *TrackSeparatorItem::updatePaintNode(QSGNode *root, UpdatePaintNodeData *) {
    if (!window() || size().isEmpty() || m_color.alpha() == 0) {
        delete root;
        return nullptr;
    }
    if (!root)
        root = new QSGNode;

    const auto dpr = qreal(float(window()->effectiveDevicePixelRatio()));
    const bool vertical = m_placement == Splitter;
    const bool aliased = m_placement == AppendTop;
    const auto origin = m_rasterOrigin * dpr;
    const auto start = vertical ? origin.x() : origin.y();
    const auto end = start + (vertical ? width() : height()) * dpr;
    const auto along = vertical ? origin.y() : origin.x();
    const auto length = (vertical ? height() : width()) * dpr;
    const auto from = (qRound(along) - along) / dpr;
    const auto extent = (qRound(along + length) - qRound(along)) / dpr;

    // The body rule is clipped to its own row. The other antialiased rules are
    // painted inside a track or splitter, and can cover the leading pixel partly.
    const auto first = m_placement == BodyTop || aliased ? qRound(start) : qFloor(start);
    const auto last = vertical ? qCeil(end) : qRound(aliased ? (start + end) * 0.5 : end);
    auto *next = root->firstChild();
    for (auto pixel = first; pixel < last; ++pixel) {
        auto *node = static_cast<QSGRectangleNode *>(next);
        if (node) {
            next = next->nextSibling();
        } else {
            node = window()->createRectangleNode();
            root->appendChildNode(node);
        }
        const auto coverage = aliased ? 1.0 : qMin(pixel + 1.0, end) - qMax(qreal(pixel), start);
        auto color = m_color;
        color.setAlphaF(color.alphaF() * coverage);
        const auto across = (pixel - start) / dpr;
        const auto line = 1.0 / dpr;
        node->setRect(vertical ? QRectF(across, from, line, extent)
                               : QRectF(from, across, extent, line));
        node->setColor(color);
    }
    while (next) {
        auto *unused = next;
        next = next->nextSibling();
        delete unused;
    }
    return root;
}
