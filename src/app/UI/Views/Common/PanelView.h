#ifndef PANELVIEW_H
#define PANELVIEW_H

#include "Global/AppGlobal.h"
#include "Interface/IPanel.h"

#include <QObject>
#include <QSize>

class PanelView : public QObject, public IPanel {
    Q_OBJECT
    Q_PROPERTY(bool active READ panelActive NOTIFY activeChanged)
public:
    explicit PanelView(AppGlobal::PanelType type, QObject *parent = nullptr)
        : QObject(parent), IPanel(type) {}

    virtual QSize sizeHint() const = 0;
    virtual QSize minimumSizeHint() const = 0;

signals:
    void layoutHintsChanged();
    void activeChanged();

private:
    void afterSetActive() final { emit activeChanged(); }
};

#endif // PANELVIEW_H
