#pragma once

#include <QQuickWidget>
#include <lite/GUI/Animation/IAnimatable.h>

namespace Audio::Internal {
    class AudioExportView final : public QQuickWidget, private IAnimatable {
        Q_OBJECT
    public:
        AudioExportView(const QUrl &source, const QVariantMap &properties, QWidget *parent);
        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    private:
        QVariantMap appearance();
        void refreshAppearance();
        bool event(QEvent *event) override;
        void updateAnimation();

        void afterSetAnimationEnabled(bool) override {
            updateAnimation();
        }

        void afterSetTimeScale(double) override {
            updateAnimation();
        }
    };
}
