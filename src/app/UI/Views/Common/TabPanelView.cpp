#include "TabPanelView.h"
#include "EditorInputSurface.h"

#include "UI/Views/Common/TabPanelPage.h"
#include "UI/Views/Common/TabPanelTitleBar.h"

#include "SegmentedTabBar.h"
#include <lite/GUI/Theme/ThemeManager.h>

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QEvent>
#include <QSizePolicy>

#include <algorithm>

namespace {
    QQuickItem *pageSlot(QQuickItem *parent) {
        auto *slot = new QQuickItem(parent);
        const auto resize = [parent, slot] { slot->setSize(parent->size()); };
        QObject::connect(parent, &QQuickItem::widthChanged, slot, resize);
        QObject::connect(parent, &QQuickItem::heightChanged, slot, resize);
        resize();
        return slot;
    }
}

TabPanelView::TabPanelView(AppGlobal::PanelType type, QWidget *parent) : PanelView(type, parent) {
    setAttribute(Qt::WA_StyledBackground);

    m_tabPanelTitleBar = new TabPanelTitleBar;

    auto titleBarHost = new QWidget;
    auto titleBarLayout = new QHBoxLayout;
    titleBarLayout->addWidget(m_tabPanelTitleBar);
    titleBarLayout->setContentsMargins(1, 0, 1, 0);
    titleBarLayout->setSpacing(0);
    titleBarHost->setLayout(titleBarLayout);
    titleBarHost->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    m_pageContent = new QStackedWidget;
    for (auto *container : {titleBarHost, static_cast<QWidget *>(m_pageContent)}) {
        auto policy = container->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        container->setSizePolicy(policy);
    }

    auto layout = new QVBoxLayout;
    layout->addWidget(titleBarHost);
    layout->addWidget(m_pageContent, 1);
    layout->setContentsMargins({});
    layout->setSpacing({});
    setLayout(layout);

    setContentsMargins({});

    connect(m_tabPanelTitleBar->tabBar(), &SegmentedTabBar::currentChanged, this,
            &TabPanelView::onSelectionChanged);
    connect(m_tabPanelTitleBar, &TabPanelTitleBar::detachRequested, this,
            &TabPanelView::detachRequested);
}

TabPanelView::~TabPanelView() {
    disconnect(m_tabPanelTitleBar->tabBar(), nullptr, this, nullptr);
    disconnect(m_slotDestroyed);
    if (m_shared) {
        for (auto *page : std::as_const(m_pages)) {
            page->attachQuickToolBar(nullptr);
            page->attachQuickContent(nullptr);
        }
        m_tabPanelTitleBar->attachQuickPresentation(nullptr);
    }
}

TabPanelTitleBar *TabPanelView::titleBar() const {
    return m_tabPanelTitleBar;
}

void TabPanelView::createPresentation() {
    QQmlComponent component(m_tabPanelTitleBar->tabBar()->engine(),
                            QUrl(QStringLiteral("qrc:/ui/EditorPanel.qml")));
    m_quickContent = qobject_cast<QQuickItem *>(component.create());
    if (!m_quickContent)
        qFatal("%s", qPrintable(component.errorString()));
    m_quickContent->setParent(this);
    m_headerSlot = m_quickContent->property("headerSlot").value<QQuickItem *>();
    m_pageSlot = m_quickContent->property("pageSlot").value<QQuickItem *>();
    for (auto *page : std::as_const(m_pages))
        addPageSlots(page);
    const auto updateHeader = [this] {
        m_quickContent->setProperty("headerHeight", m_tabPanelTitleBar->sizeHint().height());
    };
    connect(m_tabPanelTitleBar->tabBar()->quickContent(), &QQuickItem::implicitHeightChanged,
            m_quickContent, updateHeader);
    updateHeader();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &TabPanelView::updateAppearance);
    updateAppearance();
}

void TabPanelView::addPageSlots(TabPanelPage *page) {
    const PageSlots slotsForPage{pageSlot(m_pageSlot), pageSlot(m_tabPanelTitleBar->toolbarPane())};
    m_pageSlots.append(slotsForPage);
    if (m_shared) {
        page->attachQuickContent(slotsForPage.body);
        page->attachQuickToolBar(slotsForPage.toolbar);
    }
}

void TabPanelView::attachQuickPresentation(QQuickItem *slot) {
    if (slot == m_hostSlot && m_shared == bool(slot))
        return;
    if (!m_quickContent)
        createPresentation();
    disconnect(m_slotDestroyed);
    const bool changedMode = m_shared != bool(slot);
    m_shared = slot != nullptr;
    m_hostSlot = slot;
    m_quickContent->setParentItem(slot);
    if (slot)
        m_slotDestroyed = connect(slot, &QObject::destroyed, this,
                                  [this] { attachQuickPresentation(nullptr); });
    if (!changedMode)
        return;

    updatePresentedPages();
    m_tabPanelTitleBar->attachQuickPresentation(slot ? m_headerSlot : nullptr);
    for (qsizetype i = 0; i < m_pages.size(); ++i) {
        m_pages[i]->attachQuickContent(slot ? m_pageSlots[i].body : nullptr);
        m_pages[i]->attachQuickToolBar(slot ? m_pageSlots[i].toolbar : nullptr);
    }
    setAttribute(Qt::WA_TransparentForMouseEvents, m_shared);
    setAttribute(Qt::WA_NoSystemBackground, m_shared);
    m_pageContent->setVisible(!m_shared);
    m_tabPanelTitleBar->parentWidget()->setVisible(!m_shared);
}

bool TabPanelView::panelVisible() const {
    return m_shared ? EditorInputSurface(m_quickContent).isVisible() : PanelView::panelVisible();
}

void TabPanelView::afterSetActive() {
    PanelView::afterSetActive();
    updateAppearance();
}

void TabPanelView::updateAppearance() {
    if (!m_quickContent)
        return;
    auto *theme = ThemeManager::instance();
    m_quickContent->setProperty("color", theme->semanticColor(QStringLiteral("surface.panel")));
    const auto divider = theme->semanticColor(QStringLiteral("border.subtle"));
    m_quickContent->setProperty("dividerColor", divider);
    m_quickContent->setProperty(
        "outlineColor",
        panelActive() ? theme->semanticColor(QStringLiteral("border.strong")) : divider);
}

void TabPanelView::updatePresentedPages() {
    for (qsizetype i = 0; i < m_pageSlots.size(); ++i) {
        const bool selected = i == m_currentIndex;
        m_pageSlots[i].body->setVisible(selected);
        m_pageSlots[i].toolbar->setVisible(selected && m_pages[i]->isToolBarVisible());
    }
}

void TabPanelView::registerPage(TabPanelPage *page) {
    QSignalBlocker blocker(m_tabPanelTitleBar->tabBar());

    m_pages.append(page);
    m_tabPanelTitleBar->tabBar()->addTab(page->tabName());
    m_tabPanelTitleBar->toolBar()->addWidget(page->toolBar());
    m_pageContent->addWidget(page->content());
    if (m_quickContent)
        addPageSlots(page);

    connect(page, &TabPanelPage::toolBarVisibilityChanged, this,
            &TabPanelView::onToolBarVisibilityChanged);

    if (m_pages.size() == 1)
        onSelectionChanged(0);
}

bool TabPanelView::hasPage(const QString &pageId) const {
    return std::any_of(m_pages.cbegin(), m_pages.cend(),
                       [&pageId](const TabPanelPage *page) { return page->tabId() == pageId; });
}

QString TabPanelView::currentPageId() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return {};
    return m_pages.at(m_currentIndex)->tabId();
}

QString TabPanelView::currentPageName() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return {};
    return m_pages.at(m_currentIndex)->tabName();
}

AppGlobal::PanelType TabPanelView::currentPagePanelType() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return AppGlobal::Generic;
    return m_pages.at(m_currentIndex)->panelType();
}

bool TabPanelView::setCurrentPageId(const QString &pageId) {
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pages.at(i)->tabId() != pageId)
            continue;
        if (m_tabPanelTitleBar->tabBar()->currentIndex() == i)
            onSelectionChanged(i);
        else
            m_tabPanelTitleBar->tabBar()->setCurrentIndex(i);
        return true;
    }
    return false;
}

void TabPanelView::onSelectionChanged(int index) {
    if (index < 0 || index >= m_pages.size()) {
        m_currentIndex = -1;
        return;
    }

    m_currentIndex = index;
    auto *page = m_pages.at(index);
    m_tabPanelTitleBar->toolBar()->setCurrentWidget(page->toolBar());
    updateToolBarVisibility(page);
    m_pageContent->setCurrentIndex(index);
    emit currentPageChanged(page->tabId(), page->panelType());
}

void TabPanelView::onToolBarVisibilityChanged() {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return;

    auto senderPage = qobject_cast<TabPanelPage *>(sender());
    auto currentPage = m_pages.at(m_currentIndex);
    if (senderPage == currentPage) {
        updateToolBarVisibility(currentPage);
    }
}

void TabPanelView::updateToolBarVisibility(TabPanelPage *page) {
    page->toolBar()->setVisible(page->isToolBarVisible());
    updatePresentedPages();
}

void TabPanelView::changeEvent(QEvent *event) {
    PanelView::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        retranslateUi();
}

void TabPanelView::retranslateUi() {
    for (int i = 0; i < m_pages.size(); ++i)
        m_tabPanelTitleBar->tabBar()->setTabText(i, m_pages.at(i)->tabName());
}
