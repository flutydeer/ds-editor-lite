#pragma once

#include "UI/Views/Common/TabPanelPage.h"

class MixConsoleModel;
class QQuickWidget;
class QuickWidgetPresentation;

class MixConsoleView final : public TabPanelPage {
    Q_OBJECT
public:
    explicit MixConsoleView(QWidget *parent = nullptr);
    QString tabId() const override;
    QString tabName() const override;
    AppGlobal::PanelType panelType() const override;
    QWidget *toolBar() override;
    QWidget *content() override;
    void attachQuickContent(QQuickItem *slot) override;
    QQuickItem *quickContent() const;
    bool isToolBarVisible() const override;

    MixConsoleModel *mixModel() const {
        return m_model;
    }

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void refreshStyle();
    QQuickWidget *m_scene;
    QuickWidgetPresentation *m_presentation = nullptr;
    MixConsoleModel *m_model;
    QWidget *m_placeHolder;
};
