#ifndef PARAMEDITORINFOAREA_H
#define PARAMEDITORINFOAREA_H

#include <QQuickWidget>


class ParamProperties;

class ParamEditorInfoArea final : public QQuickWidget {
    Q_OBJECT

public:
    explicit ParamEditorInfoArea(QWidget *parent = nullptr);
    void setParamProperties(const ParamProperties &properties);
    void clearParamProperties();

private:
    void changeEvent(QEvent *event) override;
    void updateTheme();
};



#endif // PARAMEDITORINFOAREA_H
