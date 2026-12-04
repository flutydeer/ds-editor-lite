#pragma once

#include <QQuickWidget>

class WindowCaptionHost final : public QQuickWidget {
public:
    explicit WindowCaptionHost(QWidget *parent);
    void setTitle(const QString &text);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void changeEvent(QEvent *event) override;

private:
    void updateAppearance();
};
