#pragma once

#include <QPointer>
#include <QQuickItem>

class QPointingDevice;
class QPointerEvent;

class FocusTapObserver : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QQuickItem *overlay MEMBER m_overlay NOTIFY overlayChanged)

public:
    explicit FocusTapObserver(QQuickItem *parent = nullptr);
    ~FocusTapObserver() override;

signals:
    void overlayChanged();
    void tapped(QQuickItem *previous, QPointF scenePosition);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void watchWindow(QQuickWindow *window);
    bool observes(QPointF position) const;
    void beginTap(const QPointerEvent &event);
    void updateTap(const QPointerEvent &event, bool released);

    QPointer<QQuickWindow> m_window;
    QPointer<QQuickItem> m_overlay;
    QMetaObject::Connection m_windowChanged;
    struct Tap {
        QPointer<QQuickItem> focus;
        const QPointingDevice *device = nullptr;
        QPointF position;
        int pointerId = -1;
    } m_press;
};
