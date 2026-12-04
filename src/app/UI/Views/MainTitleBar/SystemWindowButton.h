#pragma once

#include "TitleBarSections.h"
#include <lite/GUI/Animation/IAnimatable.h>
#include <QQuickWidget>

// The widget dialog presents this control through its own title bar.
class SystemWindowButton final : public QQuickWidget, public IAnimatable {
    Q_OBJECT
public:
    using Role = WindowControl;
    explicit SystemWindowButton(Role role, QWidget *parent);
    void setChecked(bool checked);
signals:
    void clicked(bool checked);

protected:
    bool event(QEvent *event) override;
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;

private:
    void refreshAppearance();
    void updateAnimationDurations();
    Role m_role;
};
