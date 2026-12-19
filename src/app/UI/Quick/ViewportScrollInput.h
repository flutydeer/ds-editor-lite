#pragma once

#include <lite/GUI/Controls/WheelInputController.h>
#include <QPointer>
#include <QQuickItem>

class ViewportScrollInput : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QPointF contentOffset MEMBER m_offset NOTIFY metricsChanged)
    Q_PROPERTY(QSizeF contentSize MEMBER m_contentSize NOTIFY metricsChanged)
    Q_PROPERTY(qreal rowHeight MEMBER m_rowHeight NOTIFY metricsChanged)
public:
    using QQuickItem::QQuickItem;
    Q_INVOKABLE void bindViewport(QQuickItem *viewport, bool horizontalOnly);
    Q_INVOKABLE void stop() { m_wheel.stop(); }

signals:
    void metricsChanged();
    void wheelStarted();
    void horizontalScrollRequested(qreal value);
    void verticalScrollRequested(qreal value);

private:
    void installAxis(Qt::Orientation axis);
    bool eventFilter(QObject *watched, QEvent *event) override;

    WheelInputController m_wheel;
    QPointer<QQuickItem> m_viewport;
    QPointF m_offset;
    QSizeF m_contentSize;
    qreal m_rowHeight = 0;
    bool m_horizontalOnly = false;
};
