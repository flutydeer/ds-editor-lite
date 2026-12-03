#pragma once

#include <QQuickWidget>
#include <lite/GUI/Animation/IAnimatable.h>

class TaskView final : public QQuickWidget, public IAnimatable {
    Q_OBJECT
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY appearanceChanged)
    Q_PROPERTY(QFont controlFont READ font NOTIFY appearanceChanged)
    Q_PROPERTY(QPointF origin READ origin NOTIFY originChanged)
    Q_PROPERTY(int motionDuration READ motionDuration NOTIFY motionChanged)
    Q_PROPERTY(bool presented READ isVisible NOTIFY presentationChanged)

public:
    TaskView(const QUrl &source, QVariantMap initialProperties, QWidget *parent);

    const QVariantMap &colors() const { return m_colors; }
    QPointF origin() const { return m_origin; }
    int motionDuration() const { return getEffectiveAnimationTime(250); }

signals:
    void appearanceChanged();
    void originChanged();
    void motionChanged();
    void presentationChanged();

protected:
    bool event(QEvent *event) override;
    void afterSetAnimationEnabled(bool) override { emit motionChanged(); }
    void afterSetTimeScale(double) override { emit motionChanged(); }

private:
    void refreshAppearance();

    QVariantMap m_colors;
    QPointF m_origin;
};
