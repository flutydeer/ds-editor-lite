#pragma once

#include <QObject>
#include <QQuickItem>
#include <QVariantMap>

class ScreenToolTipMetrics : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE int wakeDelay() const;
    Q_INVOKABLE QVariantMap labelStyle() const;
    Q_INVOKABLE void updateWindowMask(QQuickItem *owner, QQuickItem *content) const;
    Q_INVOKABLE QPointF position(QQuickItem *owner, QPointF pointer, qreal height) const;
};
