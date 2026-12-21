#ifndef DATASET_TOOLS_TOOLTIP_H
#define DATASET_TOOLS_TOOLTIP_H

#include <lite/GUI/Animation/IAnimatable.h>
#include <QQuickWindow>
#include <functional>

class ToolTipItem;
class QPropertyAnimation;

class ToolTip : public QQuickWindow, public IAnimatable {
    Q_OBJECT
public:
    explicit ToolTip(const QString &title = {}, QObject *owner = nullptr);
    ~ToolTip() override;

    QString title() const;
    void setTitle(const QString &text);
    QString shortcutKey() const;
    void setShortcutKey(const QString &text);
    QStringList message() const;
    void setMessage(const QStringList &text);

    void setAnimationEnabled(bool enabled);
    bool animationEnabled() const;
    void showAt(const QPoint &screenPos, QWindow *presentation = nullptr);
    void showAbove(const QRect &screenRect);
    void showAbovePointer(const QPoint &screenPos, const QScreen *screen = nullptr);
    void moveAbovePointer(const QPoint &screenPos, const QScreen *screen = nullptr);
    static int pointerClearance(const QScreen *screen = nullptr);
    // Hides every visible C++ tooltip. The application calls this when an
    // in-window popup opens, replacing the native show event of a Qt::Popup.
    static void dismissAll();
    // Lets the application report popups that live inside a regular window.
    static void setPopupOpenQuery(std::function<bool()> query);
    void hideWithAnimation();
    void hideImmediately();
    QRect visibleCardGeometry() const;

    void setWindowOpacity(qreal value);
    qreal windowOpacity() const;

signals:
    void hideAnimationFinished();

protected:
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *receiver, QEvent *event) override;

private:
    static const QScreen *resolveScreen(const QPoint &position, const QScreen *screen);
    QPoint positionAbove(const QPoint &anchor, const QScreen *screen, int gap) const;
    QPoint clampToScreen(const QPoint &position, const QScreen *screen) const;
    void prepareWindow(const QScreen *screen, QWindow *presentation = nullptr);
    void fitContent(QSize size, const QScreen *screen);
    void present(const QPoint &position, const QScreen *screen);
    void updateAnimationSettings();
    void completeOpacityAnimation();

    ToolTipItem *m_card;
    QPropertyAnimation *m_opacityAnimation;
    bool m_animationEnabled = true;
    bool m_watchingPopups = false;
};

#endif // DATASET_TOOLS_TOOLTIP_H
