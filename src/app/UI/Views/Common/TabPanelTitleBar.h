#ifndef TABPANELTITLEBAR_H
#define TABPANELTITLEBAR_H

#include <lite/GUI/Animation/IAnimatable.h>

#include <QStringListModel>
#include <QSize>

class QQuickItem;
Q_MOC_INCLUDE(<QQuickItem>)
class ToolTipFilter;
class QVariantAnimation;

class TabPanelTitleBar : public QObject, public IAnimatable {
    Q_OBJECT
    Q_PROPERTY(QStringListModel *tabs READ tabs CONSTANT)
    Q_PROPERTY(bool detached MEMBER m_detached NOTIFY detachedChanged)
    Q_PROPERTY(bool allowDetach MEMBER m_allowDetach NOTIFY allowDetachChanged)
    Q_PROPERTY(bool maximized MEMBER m_maximized NOTIFY maximizedChanged)
    Q_PROPERTY(QSize toolbarHint MEMBER m_toolbarHint NOTIFY toolbarHintsChanged)
    Q_PROPERTY(QSize toolbarMinimum MEMBER m_toolbarMinimum NOTIFY toolbarHintsChanged)

public:
    explicit TabPanelTitleBar(QObject *parent = nullptr);
    ~TabPanelTitleBar() override;

    void addTab(const QString &text);
    [[nodiscard]] int tabCount() const;
    [[nodiscard]] QString tabText(int index) const;
    void setTabText(int index, const QString &text);
    [[nodiscard]] int currentIndex() const;
    Q_INVOKABLE void setCurrentIndex(int index);
    QSize sizeHint() const;
    QSize minimumSizeHint() const;

    void setDetached(bool detached);
    void setDetachButtonVisible(bool visible);
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const { return m_header; }
    QQuickItem *toolbarPane() const { return m_toolbarPane; }
    void setToolbarHints(QSize preferred, QSize minimum);

    Q_INVOKABLE void attachToolbarPane(QQuickItem *toolbar) { m_toolbarPane = toolbar; }
    Q_INVOKABLE void updateMinimumWidth(int width) { m_minimumWidth = width; }
    Q_INVOKABLE void showHint(const QString &label, QQuickItem *source);
    Q_INVOKABLE void requestDetach();
    Q_INVOKABLE void toggleMaximized();
    Q_INVOKABLE void hidePanel();

signals:
    void detachedChanged();
    void allowDetachChanged();
    void maximizedChanged();
    void toolbarHintsChanged();
    void detachRequested();
    void currentChanged(int index);

protected:
    void afterSetAnimationEnabled(bool enabled) override;
    void afterSetTimeScale(double scale) override;

private:
    QStringListModel *tabs() { return &m_tabs; }
    void setActiveStyle(bool active);
    void updateAnimationSettings();
    void updateActivationWindow();

    QQuickItem *m_header = nullptr;
    QQuickItem *m_toolbarPane = nullptr;
    ToolTipFilter *m_hint;
    QStringListModel m_tabs;

    QSize m_toolbarHint{0, 0};
    QSize m_toolbarMinimum{0, 0};
    int m_minimumWidth = 0;
    int m_currentIndex = -1;
    bool m_allowDetach = true;
    bool m_maximized = false;
    bool m_detached = false;
    QMetaObject::Connection m_activationConnection;
    QVariantAnimation *m_animation = nullptr;
    bool m_targetActive = true;
};

#endif // TABPANELTITLEBAR_H
