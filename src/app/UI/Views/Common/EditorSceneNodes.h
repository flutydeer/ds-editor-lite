#pragma once

#include "EditorGeometry.h"
#include <QQuickItem>
#include <QSGNode>

class QSGImageNode;

class EditorPlayheadNode final : public QSGNode {
public:
    void setColumns(QQuickWindow &window, const QVector<EditorOverlayRect> &columns,
                    qreal dpr = 1, const QRectF &target = {});
};

// The GUI thread prepares an image during polish. Only changed images need
// a new texture when the scene graph synchronizes.
class EditorImageNode final : public QSGNode {
public:
    static EditorImageNode *sync(QSGNode *old, QQuickWindow &window, const QImage &image,
                                 const QRectF &target);
    EditorPlayheadNode &playhead();

private:
    explicit EditorImageNode(QQuickWindow &window);
    QSGImageNode *m_image;
    EditorPlayheadNode *m_playhead = nullptr;
    qint64 m_key = 0;
};

class EditorPlayheadItem final : public QQuickItem {
public:
    explicit EditorPlayheadItem(QQuickItem *parent);
    void place(qreal physicalCenter, const QSizeF &viewport, qreal dpr, const QColor &color);

private:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    QColor m_color;
    qreal m_center = 0;
    qreal m_dpr = 1;
};
