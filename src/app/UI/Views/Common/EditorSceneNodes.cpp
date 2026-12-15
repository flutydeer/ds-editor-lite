#include "EditorSceneNodes.h"

#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGRectangleNode>
#include <QSGTexture>

void EditorPlayheadNode::setColumns(QQuickWindow &window,
                                    const QVector<EditorOverlayRect> &columns,
                                    qreal dpr, const QRectF &target) {
    auto *next = firstChild();
    for (const auto &column : columns) {
        auto *node = static_cast<QSGRectangleNode *>(next);
        if (node) {
            next = node->nextSibling();
        } else {
            node = window.createRectangleNode();
            appendChildNode(node);
        }
        const auto &pixels = column.physicalViewportRect;
        QRectF rect(target.topLeft() + pixels.topLeft() / dpr, pixels.size() / dpr);
        node->setRect(target.isEmpty() ? rect : rect.intersected(target));
        auto color = column.color;
        color.setAlphaF(qBound(0.f, color.alphaF() * column.coverage, 1.f));
        node->setColor(color);
    }
    while (next) {
        auto *unused = next;
        next = next->nextSibling();
        delete unused;
    }
}

EditorImageNode::EditorImageNode(QQuickWindow &window) : m_image(window.createImageNode()) {
    m_image->setOwnsTexture(true);
    m_image->setFiltering(QSGTexture::Nearest);
    appendChildNode(m_image);
}

EditorImageNode *EditorImageNode::sync(QSGNode *old, QQuickWindow &window, const QImage &image,
                                       const QRectF &target) {
    auto *node = static_cast<EditorImageNode *>(old);
    if (image.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node)
        node = new EditorImageNode(window);
    if (node->m_key != image.cacheKey()) {
        auto *texture = window.createTextureFromImage(image);
        if (!texture) {
            delete node;
            return nullptr;
        }
        node->m_image->setTexture(texture);
        node->m_key = image.cacheKey();
    }
    node->m_image->setRect(target);
    return node;
}

EditorPlayheadNode &EditorImageNode::playhead() {
    if (!m_playhead) {
        m_playhead = new EditorPlayheadNode;
        appendChildNode(m_playhead);
    }
    return *m_playhead;
}

EditorPlayheadItem::EditorPlayheadItem(QQuickItem *parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
}

void EditorPlayheadItem::place(qreal physicalCenter, const QSizeF &viewport, qreal dpr,
                               const QColor &color) {
    if (m_center == physicalCenter && m_dpr == dpr && size() == viewport && m_color == color)
        return;
    m_center = physicalCenter;
    m_dpr = dpr;
    m_color = color;
    setSize(viewport);
    update();
}

QSGNode *EditorPlayheadItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = old ? static_cast<EditorPlayheadNode *>(old) : new EditorPlayheadNode;
    QVector<EditorOverlayRect> columns;
    if (m_center >= -m_dpr && m_center <= width() * m_dpr + m_dpr)
        EditorGeometry::appendAntialiasedVerticalOverlay(columns, m_center, 0, height() * m_dpr,
                                                         m_dpr, m_color);
    node->setColumns(*window(), columns, m_dpr);
    return node;
}
