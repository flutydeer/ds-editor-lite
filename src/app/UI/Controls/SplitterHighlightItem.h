#pragma once

#include <QColor>
#include <QQuickItem>
#include <QVariantAnimation>

#include <lite/GUI/Animation/IAnimatable.h>

class SplitterHighlightItem : public QQuickItem, private IAnimatable {
    Q_OBJECT
    Q_PROPERTY(bool highlighted READ highlighted WRITE setHighlighted NOTIFY highlightedChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY colorChanged)

public:
    explicit SplitterHighlightItem(QQuickItem *parent = nullptr);

    bool highlighted() const { return m_highlighted; }
    void setHighlighted(bool highlighted);

signals:
    void highlightedChanged();
    void colorChanged();

protected:
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *) override;

private:
    void afterSetAnimationEnabled(bool) override;
    void afterSetTimeScale(double) override;
    void animateHighlight();
    void setProgress(qreal progress);

    QVariantAnimation m_animation;
    QColor m_color;
    QColor m_themeColor;
    qreal m_progress = 0;
    bool m_highlighted = false;
};
