#pragma once

#include <lite/GUI/Controls/WheelInputController.h>
#include <QPointer>
#include <QQuickItem>

class MixerWheelInput : public QObject {
    Q_OBJECT
    Q_PROPERTY(QQuickItem *viewport READ viewport WRITE setViewport NOTIFY viewportChanged)
public:
    explicit MixerWheelInput(QObject *parent = nullptr);

    QQuickItem *viewport() const {
        return m_viewport;
    }

    void setViewport(QQuickItem *viewport);
    Q_INVOKABLE void stop();
signals:
    void viewportChanged();

private:
    qreal limit() const;
    bool eventFilter(QObject *object, QEvent *event) override;
    QPointer<QQuickItem> m_viewport;
    WheelInputController m_wheel;
};
