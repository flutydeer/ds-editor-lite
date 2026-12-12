#include "TabPanelView.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Views/Common/TabPanelPage.h"
#include "UI/Views/Common/TabPanelTitleBar.h"


#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QEvent>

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

TabPanelView::TabPanelView(AppGlobal::PanelType type, QObject *parent)
    : PanelView(type, parent), m_tabPanelTitleBar(new TabPanelTitleBar(this)) {
    QQmlComponent component(&sharedEditorQmlEngine(),
                            QUrl(QStringLiteral("qrc:/ui/EditorPanel.qml")));
    m_quickContent = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"controller", QVariant::fromValue(this)}}));
    if (!m_quickContent)
        qFatal("%s", qPrintable(component.errorString()));
    m_quickContent->setParent(this);
    auto *headerSlot = m_quickContent->property("headerSlot").value<QQuickItem *>();
    m_pageSlot = m_quickContent->property("pageSlot").value<QQuickItem *>();
    m_tabPanelTitleBar->attachQuickPresentation(headerSlot);
    const auto *header = m_tabPanelTitleBar->quickContent();
    connect(header, &QQuickItem::implicitHeightChanged, this, &TabPanelView::layoutHintsChanged);
    connect(header, &QQuickItem::implicitWidthChanged, this, &TabPanelView::layoutHintsChanged);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::languageChanged, this, &TabPanelView::retranslateUi);
    connect(m_tabPanelTitleBar, &TabPanelTitleBar::currentChanged, this, &TabPanelView::selectPage);
    connect(m_tabPanelTitleBar, &TabPanelTitleBar::detachRequested, this,
            &TabPanelView::detachRequested);
}

TabPanelView::~TabPanelView() {
    disconnect(m_tabPanelTitleBar, nullptr, this, nullptr);
    disconnect(m_tabPanelTitleBar->quickContent(), nullptr, this, nullptr);
    for (const auto &page : std::as_const(m_pages)) {
        disconnect(page.controller, nullptr, this, nullptr);
        delete page.controller;
    }
    delete m_quickContent;
}

TabPanelTitleBar *TabPanelView::titleBar() const { return m_tabPanelTitleBar; }

void TabPanelView::attachQuickPresentation(QQuickItem *slot) {
    m_quickContent->setParentItem(slot);
}

bool TabPanelView::panelVisible() const {
    return m_quickContent->isVisible() && m_quickContent->window() &&
           m_quickContent->window()->isVisible();
}

QSize TabPanelView::sizeHint() const { return layoutSizeHint(false); }

QSize TabPanelView::minimumSizeHint() const { return layoutSizeHint(true); }

QSize TabPanelView::layoutSizeHint(bool minimum) const {
    auto header = minimum ? m_tabPanelTitleBar->minimumSizeHint() : m_tabPanelTitleBar->sizeHint();
    QSize body(0, 0);
    for (const auto &page : m_pages) {
        const auto *controller = page.controller;
        const auto hint = minimum ? controller->minimumSizeHint() : controller->sizeHint();
        body = body.expandedTo(hint);
    }
    return {qMax(header.width() + 2, body.width()), header.height() + body.height()};
}

void TabPanelView::afterSetActive() {
    emit activeChanged();
}

int TabPanelView::headerHeight() const {
    return m_tabPanelTitleBar->sizeHint().height();
}

void TabPanelView::updatePresentedPages() {
    for (qsizetype i = 0; i < m_pages.size(); ++i) {
        const auto &page = m_pages[i];
        const bool selected = i == m_currentIndex;
        page.body->setVisible(selected);
        if (page.toolbar)
            page.toolbar->setVisible(selected && page.controller->isToolBarVisible());
    }
}

void TabPanelView::registerPage(TabPanelPage *controller) {
    controller->setParent(this);
    const Page page{controller, pageSlot(m_pageSlot),
                    controller->hasToolBar() ? pageSlot(m_tabPanelTitleBar->toolbarPane()) : nullptr};
    const auto index = m_pages.size();
    m_pages.append(page);
    m_tabPanelTitleBar->addTab(controller->tabName());
    page.body->setVisible(false);
    controller->attachQuickContent(page.body);
    if (page.toolbar) {
        page.toolbar->setVisible(false);
        controller->attachQuickToolBar(page.toolbar);
    }
    connect(controller, &TabPanelPage::toolBarChanged, this, [this] {
        updateToolbarHints();
        updatePresentedPages();
    });

    updateToolbarHints();
    if (index == 0)
        m_tabPanelTitleBar->setCurrentIndex(0);
}

bool TabPanelView::hasPage(const QString &pageId) const {
    return std::any_of(m_pages.cbegin(), m_pages.cend(),
                       [&pageId](const Page &page) { return page.controller->tabId() == pageId; });
}

QString TabPanelView::currentPageId() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return {};
    return m_pages.at(m_currentIndex).controller->tabId();
}

QString TabPanelView::currentPageName() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return {};
    return m_pages.at(m_currentIndex).controller->tabName();
}

AppGlobal::PanelType TabPanelView::currentPagePanelType() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return AppGlobal::Generic;
    return m_pages.at(m_currentIndex).controller->panelType();
}

bool TabPanelView::setCurrentPageId(const QString &pageId) {
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pages.at(i).controller->tabId() != pageId)
            continue;
        if (m_tabPanelTitleBar->currentIndex() == i)
            selectPage(i);
        else
            m_tabPanelTitleBar->setCurrentIndex(i);
        return true;
    }
    return false;
}

void TabPanelView::selectPage(int index) {
    if (index < 0 || index >= m_pages.size()) {
        m_currentIndex = -1;
        updatePresentedPages();
        return;
    }

    m_currentIndex = index;
    updatePresentedPages();
    const auto *page = m_pages.at(index).controller;
    emit currentPageChanged(page->tabId(), page->panelType());
}

void TabPanelView::updateToolbarHints() {
    QSize preferred(0, 0);
    QSize minimum(0, 0);
    for (const auto &page : m_pages) {
        preferred = preferred.expandedTo(page.controller->toolBarSizeHint());
        minimum = minimum.expandedTo(page.controller->toolBarMinimumSizeHint());
    }
    m_tabPanelTitleBar->setToolbarHints(preferred, minimum);
    emit layoutHintsChanged();
}

void TabPanelView::retranslateUi() {
    for (int i = 0; i < m_pages.size(); ++i)
        m_tabPanelTitleBar->setTabText(i, m_pages.at(i).controller->tabName());
}
