#pragma once

#include <QObject>
#include <QQuickItem>
#include <QFont>

struct ToolTipLabelStyle {
    Q_GADGET
    Q_PROPERTY(QFont font MEMBER font)
    Q_PROPERTY(int left MEMBER left)
    Q_PROPERTY(int right MEMBER right)
    Q_PROPERTY(int top MEMBER top)
    Q_PROPERTY(int bottom MEMBER bottom)
public:
    QFont font;
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
};

class ScreenToolTipMetrics : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE int wakeDelay() const;
    Q_INVOKABLE ToolTipLabelStyle labelStyle() const;
    Q_INVOKABLE void updateWindowMask(QQuickItem *owner, QQuickItem *content) const;
    Q_INVOKABLE QPointF position(QQuickItem *owner, QPointF pointer, qreal height) const;
};
