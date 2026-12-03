#ifndef TABPANELVIEW_H
#define TABPANELVIEW_H

#include "UI/Views/Common/PanelView.h"
#include <QPointer>

class QStackedWidget;
class TabPanelPage;
class TabPanelTitleBar;
class QQuickItem;

class TabPanelView : public PanelView {
    Q_OBJECT

public:
    explicit TabPanelView(AppGlobal::PanelType type = AppGlobal::Generic,
                          QWidget *parent = nullptr);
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
    [[nodiscard]] QQuickItem *quickContent() const { return m_quickContent; }
    [[nodiscard]] bool panelVisible() const override;

signals:
    void detachRequested();
    void currentPageChanged(const QString &pageId, AppGlobal::PanelType panelType);

protected:
    void changeEvent(QEvent *event) override;
    void afterSetActive() override;

private slots:
    void onSelectionChanged(int index);
    void onToolBarVisibilityChanged();

private:
    void retranslateUi();
    void updateToolBarVisibility(TabPanelPage *page);
    void createPresentation();
    void addPageSlots(TabPanelPage *page);
    void updatePresentedPages();
    void updateAppearance();

    TabPanelTitleBar *m_tabPanelTitleBar;
    QStackedWidget *m_pageContent;

    QList<TabPanelPage *> m_pages;
    int m_currentIndex = -1;
    struct PageSlots {
        QQuickItem *body;
        QQuickItem *toolbar;
    };
    QQuickItem *m_quickContent = nullptr;
    QQuickItem *m_headerSlot = nullptr;
    QQuickItem *m_pageSlot = nullptr;
    QList<PageSlots> m_pageSlots;
    QPointer<QQuickItem> m_hostSlot;
    bool m_shared = false;
    QMetaObject::Connection m_slotDestroyed;
};


#endif // TABPANELVIEW_H
