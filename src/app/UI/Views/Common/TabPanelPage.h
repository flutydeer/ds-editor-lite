#ifndef TABPANELPAGE_H
#define TABPANELPAGE_H

#include "Global/AppGlobal.h"

#include <QObject>
#include <QSize>

class QQuickItem;

class TabPanelPage : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    virtual ~TabPanelPage() = default;

    virtual QString tabId() const = 0;
    virtual QString tabName() const = 0;
    virtual AppGlobal::PanelType panelType() const = 0;
    virtual bool hasToolBar() const { return false; }
    virtual QSize toolBarSizeHint() const { return {0, 0}; }
    virtual QSize toolBarMinimumSizeHint() const { return {0, 0}; }
    virtual QSize sizeHint() const { return {0, 0}; }
    virtual QSize minimumSizeHint() const { return {0, 0}; }
    virtual void attachQuickContent(QQuickItem *slot) = 0;
    virtual void attachQuickToolBar(QQuickItem *) {}
    virtual bool isToolBarVisible() const { return false; }

signals:
    void toolBarChanged();
};

#endif // TABPANELPAGE_H
