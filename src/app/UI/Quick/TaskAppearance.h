#pragma once

#include <QFont>
#include <QVariantMap>
#include <lite/GUI/Animation/IAnimatable.h>

class TaskAppearance final : public QObject, public IAnimatable {
    Q_OBJECT
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY appearanceChanged)
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY appearanceChanged)
    Q_PROPERTY(int motionDuration READ motionDuration NOTIFY motionChanged)
    Q_PROPERTY(bool presented READ presented NOTIFY presentationChanged)

public:
    explicit TaskAppearance(QObject &surface);

    const QVariantMap &colors() const {
        return m_colors;
    }

    QFont controlFont() const;

    bool presented() const {
        return m_presented;
    }

    int motionDuration() const {
        return getEffectiveAnimationTime(250);
    }

signals:
    void appearanceChanged();
    void motionChanged();
    void presentationChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

    void afterSetAnimationEnabled(bool) override {
        emit motionChanged();
    }

    void afterSetTimeScale(double) override {
        emit motionChanged();
    }

private:
    void refreshAppearance();

    QVariantMap m_colors;
    bool m_presented = false;
};
