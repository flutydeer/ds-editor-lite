#pragma once

#include "TitleBarSections.h"
#include <lite/GUI/Animation/IAnimatable.h>
#include <QFontMetrics>
#include <QList>
#include <QPointer>
#include <QRect>

class QQuickItem;
class QWindow;
class QVariantAnimation;
class WindowTitleLayout;
class TitleBarComboBox;
class ActionButtonsView;
class PlaybackView;
class MainMenuView;

class MainTitleBar : public QObject, public IAnimatable {
    Q_OBJECT

public:
    explicit MainTitleBar(MainMenuView *menuView, QWindow *owner, const TitleBarSections &sections);
    ~MainTitleBar() override;

    void setInWindowMenu(bool inWindow);
    [[nodiscard]] const TitleBarSections &sections() const { return m_sections; }
    [[nodiscard]] QList<QRect> dividerRects() const;
    [[nodiscard]] QSize sizeHint() const;
    [[nodiscard]] QSize minimumSizeHint() const;
    [[nodiscard]] int height() const;
    [[nodiscard]] int width() const;
    [[nodiscard]] const QFont &font() const { return m_font; }
    [[nodiscard]] QFontMetrics fontMetrics() const { return QFontMetrics(m_font); }
    void setFont(const QFont &font);

    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickTitleBarItem() const;
    [[nodiscard]] QQuickItem *quickTrafficLightArea() const;
    [[nodiscard]] QQuickItem *quickSystemButton(WindowControl role) const;
    [[nodiscard]] QList<QQuickItem *> quickInteractiveItems() const;
    [[nodiscard]] QQuickItem *systemButtonAt(const QPointF &windowPos) const;

    [[nodiscard]] MainMenuView *menuView() const;
    [[nodiscard]] ActionButtonsView *actionButtonsView() const { return m_actionButtonsView; }
    [[nodiscard]] PlaybackView *playbackView() const { return m_playbackView; }
    [[nodiscard]] TitleBarComboBox *titleComboBox() const { return m_titleComboBox; }
    void setTitle(const QString &title) const;

signals:
    void minimizeTriggered();
    void maximizeTriggered(bool max = false);
    void closeTriggered();
    void doubleClicked();
    void layoutHintsChanged();

protected:
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void createSystemButtons();
    void refreshSystemButtons();
    void setActiveStyle(bool active);
    void updatePresentationWindow();
    void updateAnimationSettings();

    QPointer<QWindow> m_owner;
    QPointer<MainMenuView> m_menuView;
    TitleBarSections m_sections;
    QFont m_font;
    WindowTitleLayout *m_layout;
    ActionButtonsView *m_actionButtonsView = nullptr;
    PlaybackView *m_playbackView = nullptr;
    TitleBarComboBox *m_titleComboBox = nullptr;
    QPointer<QWindow> m_presentationWindow;
    QList<QMetaObject::Connection> m_presentationConnections;
    QVariantAnimation *m_animation;
    bool m_targetActive = true;
};
