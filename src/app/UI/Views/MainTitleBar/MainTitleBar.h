#ifndef MAINTITLEBAR_H
#define MAINTITLEBAR_H

#include "TitleBarSections.h"
#include "SystemWindowButton.h"
#include <lite/GUI/Animation/IAnimatable.h>

#include <QList>
#include <QPointer>
#include <QWidget>

class QQuickItem;
class QQuickWindow;
class QVariantAnimation;
class QGraphicsOpacityEffect;
class WindowTitleLayout;
class WindowCaptionHost;
class TitleBarComboBox;
class ActionButtonsView;
class PlaybackView;
class MainMenuView;

class MainTitleBar : public QWidget, public IAnimatable {
    Q_OBJECT

public:
    // The bar is the window chrome for both the main window and a detached
    // panel window. Sections select the visible controls.
    explicit MainTitleBar(MainMenuView *menuView, QWidget *parent,
                          const TitleBarSections &sections);
    ~MainTitleBar() override;

    void setInWindowMenu(bool inWindow);
    [[nodiscard]] const TitleBarSections &sections() const;
    [[nodiscard]] QList<QRect> dividerRects() const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    // The controls keep their QObject owners when their visual tree moves to a workspace.
    void attachQuickPresentation(QQuickItem *slot, QQuickWidget *renderHost = nullptr);
    [[nodiscard]] QQuickItem *quickTitleBarItem() const;
    [[nodiscard]] QQuickItem *quickTrafficLightArea() const;
    [[nodiscard]] QQuickItem *quickSystemButton(SystemWindowButton::Role role) const;
    [[nodiscard]] QList<QQuickItem *> quickInteractiveItems() const;
    [[nodiscard]] QWidget *widgetSystemHitRegion(SystemWindowButton::Role role);
    [[nodiscard]] QList<QWidget *> widgetInteractiveHitRegions();

    [[nodiscard]] MainMenuView *menuView() const;
    [[nodiscard]] QWidget *trafficLightArea() const;
    [[nodiscard]] ActionButtonsView *actionButtonsView() const;
    [[nodiscard]] PlaybackView *playbackView() const;
    [[nodiscard]] SystemWindowButton *minimizeButton() const;
    [[nodiscard]] SystemWindowButton *maximizeButton() const;
    [[nodiscard]] SystemWindowButton *closeButton() const;

    [[nodiscard]] TitleBarComboBox *titleComboBox() const;
    void setTitle(const QString &title) const;

    // Returns the system button covering the window-level position pos, with
    // the button hit area extended to the window's right edge. Used to work
    // around the one-logical-pixel gap at the window edge where
    // QWidget::childAt never resolves to any child (non-integral DPR only).
    [[nodiscard]] SystemWindowButton *systemButtonAt(const QPointF &windowPos) const;

signals:
    void minimizeTriggered();
    void maximizeTriggered(bool max = false);
    void closeTriggered();
    void doubleClicked();

protected:
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void createSystemButtons();
    void setActiveStyle(bool active);
    void setPresentationOpacity(qreal opacity);
    void updatePresentationWindow();
    void updateAnimationSettings();

    QWidget *m_window;
    MainMenuView *m_menuView;
    TitleBarSections m_sections;
    WindowTitleLayout *m_layout = nullptr;
    QWidget *m_trafficLightArea = nullptr;
    ActionButtonsView *m_actionButtonsView = nullptr;
    PlaybackView *m_playbackView = nullptr;
    SystemWindowButton *m_btnMin = nullptr;
    SystemWindowButton *m_btnMax = nullptr;
    SystemWindowButton *m_btnClose = nullptr;
    TitleBarComboBox *m_titleComboBox = nullptr;
    WindowCaptionHost *m_windowCaption = nullptr;
    QPointer<QQuickItem> m_quickSlot;
    QPointer<QQuickWidget> m_widgetRenderHost;
    QPointer<QQuickWindow> m_presentationWindow;
    QList<QMetaObject::Connection> m_presentationConnections;
    QGraphicsOpacityEffect *m_opacityEffect;
    QVariantAnimation *m_animation;
    qreal m_presentationOpacity = 1;
    bool m_targetActive = true;
};

#endif // MAINTITLEBAR_H
