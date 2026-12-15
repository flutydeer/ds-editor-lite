#pragma once

#include <QObject>
#include <QQuickItem>

class ScreenToolTipMetrics : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    Q_INVOKABLE static int wakeDelayMs(bool reshow = false) {
        return reshow ? 2000 : 700;
    }
    Q_INVOKABLE QPointF position(QQuickItem *owner, QPointF pointer, qreal height) const;
};
