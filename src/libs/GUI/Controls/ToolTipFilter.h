#ifndef TOOLTIPFILTER_H
#define TOOLTIPFILTER_H

#include <QTimer>
#include <QPointer>
#include <QStringList>

class ToolTip;
class QQuickItem;
class QWindow;

class ToolTipFilter : public QObject {

public:
    explicit ToolTipFilter(QObject *parent, int showDelay = 1000, bool animation = true);
    ~ToolTipFilter() override;

    void setTitle(const QString &text);
    void setHovered(bool hovered, QQuickItem *source = nullptr);
    void setShortcutKey(const QString &text);
    void setMessage(const QStringList &text);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void showToolTip();
    void hideToolTip();

    QTimer m_timer;
    QPointer<ToolTip> m_tooltip;
    QPointer<QQuickItem> m_hoverItem;
    QPointer<QWindow> m_hoverWindow;
    QString m_title;
    QString m_shortcutKey;
    QStringList m_message;
    const bool m_animationEnabled;
};

#endif // TOOLTIPFILTER_H
