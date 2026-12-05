#ifndef TOOLTIPFILTER_H
#define TOOLTIPFILTER_H

#include <QTimer>
#include <QPointer>

class ToolTip;
class QQuickItem;
class QWindow;

class ToolTipFilter : public QObject {

public:
    explicit ToolTipFilter(QObject *parent, int showDelay = 1000, bool followCursor = false,
                           bool animation = true);
    ~ToolTipFilter() override;

    [[nodiscard]] int showDelay() const;
    void setShowDelay(int delay);
    [[nodiscard]] bool followCursor() const;
    void setFollowCursor(bool on);
    [[nodiscard]] bool animation() const;
    void setAnimation(bool on);
    [[nodiscard]] QString title() const;
    void setTitle(const QString &text);
    void setHovered(bool hovered, QQuickItem *source = nullptr);
    [[nodiscard]] QString shortcutKey() const;
    void setShortcutKey(const QString &text);
    [[nodiscard]] QList<QString> message() const;
    void setMessage(const QList<QString> &text);
    void appendMessage(const QString &text);
    void clearMessage();

protected:
    QTimer m_timer;
    QPointer<ToolTip> m_tooltip;
    QWidget *m_widget = nullptr;
    QString m_title;
    int m_showDelay;
    bool m_followCursor;
    bool m_animationEnabled;
    bool mouseInParent = false;
    QString m_shortcutKey;
    QList<QString> m_message;

    void showToolTip();
    void hideToolTip();

    bool eventFilter(QObject *object, QEvent *event) override;

private:
    QPointer<QQuickItem> m_hoverItem;
    QPointer<QWindow> m_hoverWindow;
};



#endif // TOOLTIPFILTER_H
