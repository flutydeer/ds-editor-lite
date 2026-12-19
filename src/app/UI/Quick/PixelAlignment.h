#pragma once

#include <QQuickPaintedItem>

// Full-window, untransformed root of an editor or dialog scene.
class ScreenRoot : public QQuickItem {
    Q_OBJECT
public:
    explicit ScreenRoot(QQuickItem *parent = nullptr);

protected:
    void geometryChange(const QRectF &geometry, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    QSGNode *updatePaintNode(QSGNode *, UpdatePaintNodeData *data) override;

private:
    QMetaObject::Connection m_backgroundChanged;
};

class PixelAlignedItem : public QQuickItem {
public:
    explicit PixelAlignedItem(QQuickItem *parent = nullptr);
    QRectF clipRect() const override;
};

// Align the outer edges of a decoration without rounding its stroke width.
class PixelAlignedFrame : public PixelAlignedItem {
    Q_OBJECT
    Q_PROPERTY(QRectF pixelBounds READ clipRect NOTIFY pixelBoundsChanged)

public:
    using PixelAlignedItem::PixelAlignedItem;

signals:
    void pixelBoundsChanged();

protected:
    void geometryChange(const QRectF &geometry, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
};

class PixelAlignedRect : public PixelAlignedItem {
    Q_OBJECT
    Q_PROPERTY(QColor color MEMBER m_color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(Qt::Edge edge MEMBER m_edge NOTIFY edgeChanged)

public:
    explicit PixelAlignedRect(QQuickItem *parent = nullptr, Qt::Edge edge = {});
    void setColor(const QColor &color);

signals:
    void colorChanged();
    void edgeChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *) override;

private:
    QColor m_color;
    Qt::Edge m_edge;
};

// A screen-resolution painter surface. Sampling and geometry apply only to the
// painted texture, not to child items, pointer coordinates or the layout.
class PixelAlignedPaintedItem : public QQuickPaintedItem {
public:
    explicit PixelAlignedPaintedItem(QQuickItem *parent = nullptr);
    QRectF clipRect() const override;

protected:
    [[nodiscard]] qreal screenScale() const;
    void useScreenScale(QPainter &painter) const;
    QPointF textureOffset() const;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) final;
};
