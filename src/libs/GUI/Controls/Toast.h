#ifndef TOAST_H
#define TOAST_H

#include <lite/Core/Singleton.h>
#include <lite/GUI/Animation/IAnimatable.h>
#include <lite/ADT/Queue.h>

#include <QPointer>
#include <QTimer>
#include <QPropertyAnimation>

class QQuickWindow;
class QWidget;
class QWindow;

class Toast : public QObject, public IAnimatable {
    Q_OBJECT

private:
    explicit Toast(QObject *parent = nullptr);
    ~Toast() override;

public:
    LITE_SINGLETON_DECLARE_INSTANCE(Toast)
    Q_DISABLE_COPY_MOVE(Toast)

public:
    static void setGlobalContext(QWidget *context);
    static void setPresentationWindow(QQuickWindow *window);
    static void show(const QString &message);

protected:
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void hideToast();

private:
    void setContext(QObject *context);
    void showNextToast();
    void destroyCurrentToast();
    void finishCurrentToast();
    void updateAnimationSettings();
    [[nodiscard]] QWindow *ownerWindow() const;
    [[nodiscard]] QPoint targetPos(const QWindow &owner) const;

    QPointer<QObject> m_context;
    QMetaObject::Connection m_contextDestroyed;
    QPointer<QQuickWindow> m_toastWindow;
    Queue<QString> m_queue;
    QTimer m_keepOnScreenTimer;
    QPropertyAnimation m_opacityAnimation;
    QPropertyAnimation m_posAnimation;
    bool m_hiding = false;
};



#endif // TOAST_H
