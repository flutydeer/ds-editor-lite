#ifndef PARAMEDITORINFOAREA_H
#define PARAMEDITORINFOAREA_H

#include <QQuickWidget>


class ParamProperties;
class ParamValueAxis;
class QuickWidgetPresentation;

class ParamEditorInfoArea final : public QQuickWidget {
    Q_OBJECT

public:
    explicit ParamEditorInfoArea(QWidget *parent = nullptr);
    void setParamProperties(const ParamProperties &properties);
    void clearParamProperties();
    void attachQuickPresentation(QQuickItem *slot);
    void syncQuickOrigin();

private:
    void changeEvent(QEvent *event) override;
    void updateTheme();
    void setOrigin(QPointF origin);
    ParamValueAxis *m_axis = nullptr;
    QuickWidgetPresentation *m_presentation = nullptr;
};



#endif // PARAMEDITORINFOAREA_H
