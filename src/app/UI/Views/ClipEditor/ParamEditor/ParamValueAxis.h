#ifndef PARAMVALUEAXIS_H
#define PARAMVALUEAXIS_H

#include <QQuickPaintedItem>
#include <QFont>
#include <QImage>
#include <functional>

class ParamValueAxis : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QColor panelColor MEMBER m_panelColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor textColor MEMBER m_textColor NOTIFY appearanceChanged)
    Q_PROPERTY(QFont labelFont MEMBER m_labelFont NOTIFY appearanceChanged)
    Q_PROPERTY(QString upperValue MEMBER m_upperValue NOTIFY appearanceChanged)
    Q_PROPERTY(QString lowerValue MEMBER m_lowerValue NOTIFY appearanceChanged)
    Q_PROPERTY(QPointF pixelOffset MEMBER m_pixelOffset NOTIFY appearanceChanged)
    Q_PROPERTY(int labelHeight READ labelHeight NOTIFY appearanceChanged)

public:
    explicit ParamValueAxis(QQuickItem *parent = nullptr);
    int labelHeight() const;
    void setHostBackground(std::function<QImage()> source);

signals:
    void appearanceChanged();

private:
    void paint(QPainter *painter) override;
    void updatePolish() override;
    std::function<QImage()> m_backgroundSource;
    QImage m_background;
    QColor m_panelColor;
    QColor m_textColor;
    QFont m_labelFont;
    QString m_upperValue;
    QString m_lowerValue;
    QPointF m_pixelOffset;
};

#endif // PARAMVALUEAXIS_H
