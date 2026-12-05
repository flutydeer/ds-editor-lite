#pragma once

#include <lite/GUI/Animation/IAnimatable.h>
#include <QQuickWidget>

class DialogTitleBar final : public QQuickWidget, private IAnimatable {
    Q_OBJECT
public:
    explicit DialogTitleBar(QWidget *parent = nullptr, bool trafficLightArea = false);
    QWidget *closeButton() const;
    QWidget *trafficLightArea() const;
    bool containsCloseButton(const QPointF &windowPos) const;
    QSize sizeHint() const override;

signals:
    void closeTriggered();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateAppearance();
    void updateNativeArea();
    void afterSetAnimationEnabled(bool) override { updateAppearance(); }
    void afterSetTimeScale(double) override { updateAppearance(); }

    QWidget *m_window;
    QWidget *m_nativeArea;
    const bool m_trafficLights;
};
