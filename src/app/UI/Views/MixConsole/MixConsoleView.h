#pragma once

#include "UI/Views/Common/TabPanelPage.h"

class MixConsoleModel;
class QQuickWidget;

class MixConsoleView final : public TabPanelPage {
    Q_OBJECT
public:
    explicit MixConsoleView(QWidget *parent = nullptr);
    ~MixConsoleView() override;
    QString tabId() const override;
    QString tabName() const override;
    AppGlobal::PanelType panelType() const override;
    QSize sizeHint() const override;
    void attachQuickContent(QQuickItem *slot) override;
    QQuickItem *quickContent() const { return m_content; }

    MixConsoleModel *mixModel() const {
        return m_model;
    }

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void createStandalonePresentation();
    void refreshStyle();
    QQuickWidget *m_standalone = nullptr;
    QQuickItem *m_content = nullptr;
    MixConsoleModel *m_model;
};
