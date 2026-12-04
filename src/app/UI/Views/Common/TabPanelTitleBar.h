#ifndef TABPANELTITLEBAR_H
#define TABPANELTITLEBAR_H

#include <lite/GUI/Animation/IAnimatable.h>

#include <QStringListModel>
#include <QWidget>

class QQuickItem;
class ToolTipFilter;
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

    void addTab(const QString &text);
    [[nodiscard]] int tabCount() const;
    [[nodiscard]] QString tabText(int index) const;
    void setTabText(int index, const QString &text);
    [[nodiscard]] QRect tabRect(int index) const;
    [[nodiscard]] int currentIndex() const;
    void setCurrentIndex(int index);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    void setDetached(bool detached);
    void setDetachButtonVisible(bool visible);
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const { return m_header; }
    QQuickItem *toolbarPane() const { return m_toolbarPane; }
    void setToolbarHints(QSize preferred, QSize minimum);

signals:
    void detachRequested();
    void currentChanged(int index);

protected:
    void changeEvent(QEvent *event) override;
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;

private:
    void retranslateUi();
    void setActiveStyle(bool active);
    void updateAnimationSettings();
    void updateTheme();
    void updateActivationWindow();

private slots:
    void toggleMaximized();
    void hidePanel();
    void showHint(const QString &text, QQuickItem *source);
    void selectionChanged();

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
    QQuickItem *m_tabStrip = nullptr;
    QQuickItem *m_toolbarPane = nullptr;
    ToolTipFilter *m_hint;
    QStringListModel m_tabs;

    bool m_detached = false;
    QMetaObject::Connection m_activationConnection;
    QVariantAnimation *m_animation = nullptr;
    bool m_targetActive = true;
};

#endif // TABPANELTITLEBAR_H
