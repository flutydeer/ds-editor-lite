#pragma once

#include <lite/GUI/Animation/IAnimatable.h>
#include <QQuickWidget>

// The document window registers the Quick button with its native window agent.
class SystemWindowButton final : public QQuickWidget, public IAnimatable {
    Q_OBJECT
public:
    enum class Role { Minimize, Maximize, Close };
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
