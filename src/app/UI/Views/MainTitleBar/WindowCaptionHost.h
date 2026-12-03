#pragma once

#include <QQuickWidget>

class WindowCaptionHost final : public QQuickWidget {
public:
    enum class Role { DetachedPanel, Dialog };
    WindowCaptionHost(Role role, QWidget *parent);
    void setTitle(const QString &text);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void changeEvent(QEvent *event) override;

private:
    void updateAppearance();
    Role m_role;
};
