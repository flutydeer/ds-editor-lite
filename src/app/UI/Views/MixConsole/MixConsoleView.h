#pragma once

#include "UI/Views/Common/TabPanelPage.h"

class MixConsoleModel;

class MixConsoleView final : public TabPanelPage {
    Q_OBJECT
public:
    explicit MixConsoleView(QObject *parent = nullptr);
    ~MixConsoleView() override;
    QString tabId() const override;
    QString tabName() const override;
    AppGlobal::PanelType panelType() const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
    void attachQuickContent(QQuickItem *slot) override;
    QQuickItem *quickContent() const { return m_content; }

    MixConsoleModel *mixModel() const {
        return m_model;
    }

private:
    void refreshStyle();
    QQuickItem *m_content = nullptr;
    MixConsoleModel *m_model;
};
