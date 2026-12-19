#pragma once

#include "QuickFormDialog.h"

class OKCancelDialog : public QuickFormDialog {
    Q_OBJECT

public:
    explicit OKCancelDialog(WindowDialogs::Owner parent = {}, Frame frame = Frame::Application);

    void setOkEnabled(bool enabled);
    [[nodiscard]] bool okEnabled() const { return m_okEnabled; }
    void setCancelEnabled(bool enabled);
    [[nodiscard]] bool cancelEnabled() const { return m_cancelEnabled; }

public slots:
    void accept() override;

protected:
    void fitToForm();

private:
    void refreshCommands();
    bool m_okEnabled = true;
    bool m_cancelEnabled = true;
};
