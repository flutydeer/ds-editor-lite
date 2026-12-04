#ifndef PARAMEDITORINFOAREA_H
#define PARAMEDITORINFOAREA_H

#include <QObject>


class ParamProperties;
class ParamValueAxis;
class QQuickItem;

class ParamEditorInfoArea final : public QObject {
    Q_OBJECT

public:
    explicit ParamEditorInfoArea(QObject *parent = nullptr);
    void setParamProperties(const ParamProperties &properties);
    void clearParamProperties();
    void attachQuickPresentation(QQuickItem *slot);
    void syncQuickOrigin();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void updateTheme();
    void setOrigin(QPointF origin);
    ParamValueAxis *m_axis = nullptr;
};



#endif // PARAMEDITORINFOAREA_H
