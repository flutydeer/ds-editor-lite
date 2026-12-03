#ifndef TABPANELTITLEBAR_H
#define TABPANELTITLEBAR_H

#include <lite/GUI/Animation/IAnimatable.h>

#include <QWidget>

class SegmentedTabBar;
class QStackedWidget;
class QQuickItem;
class ToolTipFilter;
class QGraphicsOpacityEffect;
class QVariantAnimation;

class TabPanelTitleBar : public QWidget, public IAnimatable {
    Q_OBJECT
    Q_PROPERTY(QColor iconColor READ iconColor WRITE setIconColor)
    Q_PROPERTY(QColor iconDisabledColor READ iconDisabledColor WRITE setIconDisabledColor)
    Q_PROPERTY(QColor iconOnColor READ iconOnColor WRITE setIconOnColor)
    Q_PROPERTY(QColor iconOnDisabledColor READ iconOnDisabledColor WRITE setIconOnDisabledColor)

public:
    explicit TabPanelTitleBar(QWidget *parent = nullptr);
    ~TabPanelTitleBar() override;

    [[nodiscard]] SegmentedTabBar *tabBar() const;
    [[nodiscard]] QStackedWidget *toolBar() const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    void setDetached(bool detached);
    void setDetachButtonVisible(bool visible);
    void attachQuickPresentation(QQuickItem *slot);
    QQuickItem *toolbarPane() const { return m_toolbarPane; }

signals:
    void detachRequested();

protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;

private:
    void retranslateUi();
    void setActiveStyle(bool active);
    void updateAnimationSettings();
    void updateTheme();
    void updateToolbarHints();
    void placeToolbar();

private slots:
    void toggleMaximized();
    void hidePanel();
    void showHint(const QString &text);

private:
    [[nodiscard]] QColor iconColor() const;
    void setIconColor(const QColor &color);
    [[nodiscard]] QColor iconDisabledColor() const;
    void setIconDisabledColor(const QColor &color);
    [[nodiscard]] QColor iconOnColor() const;
    void setIconOnColor(const QColor &color);
    [[nodiscard]] QColor iconOnDisabledColor() const;
    void setIconOnDisabledColor(const QColor &color);

    QColor m_iconColor = {240, 240, 240};
    QColor m_iconDisabledColor = {240, 240, 240, 102};
    QColor m_iconOnColor = {155, 186, 255};
    QColor m_iconOnDisabledColor = {155, 186, 255, 102};

    QQuickItem *m_header = nullptr;
    QQuickItem *m_toolbarPane = nullptr;
    SegmentedTabBar *m_tabBar;
    QStackedWidget *m_toolBar;
    ToolTipFilter *m_hint;

    bool m_detached = false;
    bool m_shared = false;
    QGraphicsOpacityEffect *m_opacityEffect = nullptr;
    QVariantAnimation *m_animation = nullptr;
    bool m_targetActive = true;
};

#endif // TABPANELTITLEBAR_H
