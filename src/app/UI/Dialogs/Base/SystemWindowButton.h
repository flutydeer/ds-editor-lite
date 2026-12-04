#pragma once

#include <lite/GUI/Animation/IAnimatable.h>
#include <QQuickWidget>

// The widget dialog presents this control through its own title bar.
class SystemWindowButton final : public QQuickWidget, public IAnimatable {
    Q_OBJECT
public:
    explicit SystemWindowButton(QWidget *parent);
signals:
    void clicked(bool checked);

protected:
    bool event(QEvent *event) override;
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;

private:
    void refreshAppearance();
    void updateAnimationDurations();
};
