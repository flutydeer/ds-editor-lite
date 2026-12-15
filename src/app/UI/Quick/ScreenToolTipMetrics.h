#pragma once

#include <QObject>
#include <QQuickItem>

class ScreenToolTipMetrics : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE static int wakeDelay() { return 700; }
    static constexpr int reshowDelay = 2000;
    Q_INVOKABLE QPointF position(QQuickItem *owner, QPointF pointer, qreal height) const;
};
