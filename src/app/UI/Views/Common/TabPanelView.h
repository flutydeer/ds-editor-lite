#ifndef TABPANELVIEW_H
#define TABPANELVIEW_H

#include "UI/Views/Common/PanelView.h"

class TabPanelPage;
class TabPanelTitleBar;
class QQuickItem;
Q_MOC_INCLUDE(<QQuickItem>)

class TabPanelView : public PanelView {
    Q_OBJECT
    Q_PROPERTY(bool active READ panelActive NOTIFY activeChanged)
    Q_PROPERTY(int headerHeight READ headerHeight NOTIFY layoutHintsChanged)

public:
    explicit TabPanelView(AppGlobal::PanelType type = AppGlobal::Generic,
                          QObject *parent = nullptr);
    ~TabPanelView() override;

    void registerPage(TabPanelPage *page);
    [[nodiscard]] bool hasPage(const QString &pageId) const;
    [[nodiscard]] QString currentPageId() const;
    // The translated display name of the current page. Used by the detached
    // window title so the taskbar entry can be told apart from the main window.
    [[nodiscard]] QString currentPageName() const;
    [[nodiscard]] AppGlobal::PanelType currentPagePanelType() const;
    bool setCurrentPageId(const QString &pageId);

    [[nodiscard]] TabPanelTitleBar *titleBar() const;
    void attachQuickPresentation(QQuickItem *slot);
    Q_INVOKABLE void attachPanes(QQuickItem *header, QQuickItem *page);
    [[nodiscard]] QQuickItem *quickContent() const { return m_quickContent; }
    [[nodiscard]] bool panelVisible() const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void activeChanged();
    void detachRequested();
    void currentPageChanged(const QString &pageId, AppGlobal::PanelType panelType);

protected:
    void afterSetActive() override;

private:
    void retranslateUi();
    void selectPage(int index);
    void updateToolbarHints();
    void updatePresentedPages();
    int headerHeight() const;
    QSize layoutSizeHint(bool minimum) const;

    TabPanelTitleBar *m_tabPanelTitleBar;
    struct Page {
        TabPanelPage *controller;
        QQuickItem *body;
        QQuickItem *toolbar;
    };
    QList<Page> m_pages;
    int m_currentIndex = -1;
    QQuickItem *m_quickContent = nullptr;
    QQuickItem *m_pageSlot = nullptr;
};


#endif // TABPANELVIEW_H
