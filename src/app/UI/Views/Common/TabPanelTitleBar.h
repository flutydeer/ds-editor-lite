#ifndef TABPANELTITLEBAR_H
#define TABPANELTITLEBAR_H

#include <lite/GUI/Animation/IAnimatable.h>

#include <QStringListModel>
#include <QRect>

class QQuickItem;
class ToolTipFilter;
class QVariantAnimation;

class TabPanelTitleBar : public QObject, public IAnimatable {
    Q_OBJECT

public:
    explicit TabPanelTitleBar(QObject *parent = nullptr);
    ~TabPanelTitleBar() override;

    void addTab(const QString &text);
    [[nodiscard]] int tabCount() const;
    [[nodiscard]] QString tabText(int index) const;
    void setTabText(int index, const QString &text);
    [[nodiscard]] QRect tabRect(int index) const;
    [[nodiscard]] int currentIndex() const;
    void setCurrentIndex(int index);
    QSize sizeHint() const;
    QSize minimumSizeHint() const;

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
