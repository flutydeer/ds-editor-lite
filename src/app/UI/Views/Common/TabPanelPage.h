#ifndef TABPANELPAGE_H
#define TABPANELPAGE_H

#include "Global/AppGlobal.h"

#include <QObject>
#include <QWidget>

class QQuickItem;

class TabPanelPage : public QWidget {
    Q_OBJECT

public:
    explicit TabPanelPage(QWidget *parent = nullptr) : QWidget(parent) {
    }

    virtual ~TabPanelPage() = default;

    virtual QString tabId() const = 0;
    virtual QString tabName() const = 0;
    virtual AppGlobal::PanelType panelType() const = 0;
    virtual QWidget *toolBar() = 0;
    virtual QWidget *content() = 0;
    virtual void attachQuickContent(QQuickItem *slot) = 0;
    virtual void attachQuickToolBar(QQuickItem *) {}
    virtual bool isToolBarVisible() const = 0;

signals:
    void toolBarVisibilityChanged();
};

#endif // TABPANELPAGE_H
