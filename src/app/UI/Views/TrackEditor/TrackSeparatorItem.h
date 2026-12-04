#pragma once

#include <QColor>
#include <QQuickItem>

class TrackSeparatorItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY appearanceChanged)
    Q_PROPERTY(Placement placement READ placement WRITE setPlacement NOTIFY appearanceChanged)
    Q_PROPERTY(QPointF rasterOrigin READ rasterOrigin WRITE setRasterOrigin NOTIFY appearanceChanged)

public:
    enum Placement { BodyTop, RowBottom, AppendTop, Splitter };
    Q_ENUM(Placement)

    explicit TrackSeparatorItem(QQuickItem *parent = nullptr);

    QColor color() const { return m_color; }
    void setColor(const QColor &color);
    Placement placement() const { return m_placement; }
    void setPlacement(Placement placement);
    QPointF rasterOrigin() const { return m_rasterOrigin; }
    void setRasterOrigin(const QPointF &origin);

signals:
    void appearanceChanged();

private:
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    QSGNode *updatePaintNode(QSGNode *root, UpdatePaintNodeData *) override;

    Placement m_placement = BodyTop;
    QColor m_color = Qt::transparent;
    QPointF m_rasterOrigin;
};
