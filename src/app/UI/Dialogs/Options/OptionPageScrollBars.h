#pragma once

#include <lite/GUI/Controls/WheelInputController.h>
#include <QPointer>
#include <QQuickItem>

class OptionPageScrollBars : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QQuickItem *viewport READ viewport WRITE setViewport NOTIFY viewportChanged)
    Q_PROPERTY(qreal contentHeight MEMBER m_contentHeight NOTIFY metricsChanged)
    Q_PROPERTY(qreal contentY MEMBER m_contentY NOTIFY metricsChanged)
public:
    explicit OptionPageScrollBars(QQuickItem *parent = nullptr);

    QQuickItem *viewport() const {
        return m_viewport;
    }

    void setViewport(QQuickItem *viewport);

    Q_INVOKABLE void stopWheelMotion() {
        m_wheel.stop();
    }

signals:
    void viewportChanged();
    void metricsChanged();
    void scrollRequested(qreal offset);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;

    QPointer<QQuickItem> m_viewport;
    WheelInputController m_wheel;
    qreal m_contentHeight = 0;
    qreal m_contentY = 0;
};
