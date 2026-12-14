#ifndef PARAMVALUEAXIS_H
#define PARAMVALUEAXIS_H

#include "UI/Quick/PixelAlignment.h"
#include <QFont>

class ParamValueAxis : public PixelAlignedPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QColor panelColor MEMBER m_panelColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor textColor MEMBER m_textColor NOTIFY appearanceChanged)
    Q_PROPERTY(QFont labelFont MEMBER m_labelFont NOTIFY appearanceChanged)
    Q_PROPERTY(QString upperValue MEMBER m_upperValue NOTIFY appearanceChanged)
    Q_PROPERTY(QString lowerValue MEMBER m_lowerValue NOTIFY appearanceChanged)
    Q_PROPERTY(int labelHeight READ labelHeight NOTIFY appearanceChanged)

public:
    explicit ParamValueAxis(QQuickItem *parent = nullptr);
    int labelHeight() const;
    void setValues(const QString &upper, const QString &lower);

signals:
    void appearanceChanged();

private:
    void paint(QPainter *painter) override;
    QColor m_panelColor;
    QColor m_textColor;
    QFont m_labelFont;
    QString m_upperValue;
    QString m_lowerValue;
};

#endif // PARAMVALUEAXIS_H
