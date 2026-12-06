#pragma once

#include <QQuickPaintedItem>

class SettingsControlStroke : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Kind kind MEMBER m_kind NOTIFY inkChanged)
    Q_PROPERTY(QColor inactive MEMBER m_inactive NOTIFY inkChanged)
    Q_PROPERTY(QColor active MEMBER m_active NOTIFY inkChanged)
    Q_PROPERTY(QColor thumb MEMBER m_thumb NOTIFY inkChanged)
    Q_PROPERTY(QColor thumbOn MEMBER m_thumbOn NOTIFY inkChanged)
    Q_PROPERTY(QColor border MEMBER m_border NOTIFY inkChanged)
    Q_PROPERTY(qreal position MEMBER m_position NOTIFY inkChanged)
    Q_PROPERTY(qreal startPosition MEMBER m_start NOTIFY inkChanged)
    Q_PROPERTY(qreal thumbScale MEMBER m_thumbScale NOTIFY inkChanged)
    Q_PROPERTY(QPointF offset MEMBER m_offset NOTIFY inkChanged)
public:
    enum Kind { Divider, Switch, Slider };
    Q_ENUM(Kind)
    explicit SettingsControlStroke(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

signals:
    void inkChanged();

private:
    Kind m_kind = Divider;
    QColor m_inactive, m_active, m_thumb, m_thumbOn, m_border;
    qreal m_position = 0;
    qreal m_start = 0;
    qreal m_thumbScale = 1;
    QPointF m_offset;
};
