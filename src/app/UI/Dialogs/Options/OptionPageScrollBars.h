#pragma once

#include <QQuickItem>
class EditorScrollBars;

class OptionPageScrollBars : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(qreal contentHeight MEMBER m_contentHeight NOTIFY metricsChanged)
    Q_PROPERTY(qreal contentY MEMBER m_contentY NOTIFY metricsChanged)
public:
    explicit OptionPageScrollBars(QQuickItem *parent = nullptr);
signals:
    void metricsChanged();
    void scrollRequested(qreal offset);

private:
    qreal m_contentHeight = 0;
    qreal m_contentY = 0;
};
