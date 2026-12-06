#ifndef TOOLTIPFILTER_H
#define TOOLTIPFILTER_H

#include <QTimer>
#include <QPointer>
#include <QStringList>

class ToolTip;
class QQuickItem;
class QWindow;
Q_MOC_INCLUDE(<QQuickItem>)

class ToolTipFilter : public QObject {
    Q_OBJECT
public:
    explicit ToolTipFilter(QObject *parent, int showDelay = 1000, bool animation = true);
    ~ToolTipFilter() override;

    void setTitle(const QString &text);
    void setHovered(bool hovered, QQuickItem *source = nullptr);
    void setShortcutKey(const QString &text);
    void setMessage(const QStringList &text);
    void cancelHover(QQuickItem *source = nullptr);

public slots:
    void updateHint(const QString &title, QQuickItem *source);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void showToolTip();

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
