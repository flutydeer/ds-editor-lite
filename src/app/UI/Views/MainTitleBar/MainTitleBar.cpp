#include "MainTitleBar.h"

#include "ActionButtonsView.h"
#include "MainMenuView.h"
#include "PlaybackView.h"
#include "TitleBarQuickView.h"
#include "TitleBarComboBox.h"
#include "WindowCaptionHost.h"
#include "WindowTitleLayout.h"

#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QMouseEvent>
#include <QVariantAnimation>

#include <utility>

namespace {
    constexpr int kTitleBarHeight = 40;
    constexpr int kTrafficLightAreaWidth = 74;

}

MainTitleBar::MainTitleBar(MainMenuView *menuView, QWidget *parent,
                           const TitleBarSections &sections)
    : QWidget(parent), m_window(parent), m_menuView(menuView), m_sections(sections) {
    setAttribute(Qt::WA_StyledBackground);

    if (sections.trafficLightArea) {
        // QWindowKit centres the native buttons within this placeholder.
        m_trafficLightArea = new QWidget(this);
        m_trafficLightArea->setFixedSize(kTrafficLightAreaWidth, kTitleBarHeight);
    }
    if (sections.playback)
        m_playbackView = new PlaybackView(this);
    if (sections.projectSelector)
        m_titleComboBox = new TitleBarComboBox(this);
    if (sections.windowCaption)
        m_windowCaption = new WindowCaptionHost(WindowCaptionHost::Role::DetachedPanel, this);
    if (sections.documentActions) {
        m_actionButtonsView = new ActionButtonsView(this);
        if (menuView)
            connect(m_actionButtonsView, &ActionButtonsView::saveTriggered,
                    menuView->actionSave(), &QAction::trigger);
    }
    if (sections.systemButtons)
        createSystemButtons();

    if (m_menuView)
        m_menuView->setInWindowMenu(m_sections.mainMenu);
    setFixedHeight(kTitleBarHeight);
    m_layout = new WindowTitleLayout(*this, m_sections,
                                     {m_trafficLightArea, m_menuView, m_titleComboBox,
                                      m_windowCaption, m_actionButtonsView, m_playbackView,
                                      m_btnMin, m_btnMax, m_btnClose});
    connect(m_layout->rootObject(), &QQuickItem::windowChanged, this,
            &MainTitleBar::updatePresentationWindow, Qt::QueuedConnection);
    connect(m_layout->rootObject(), SIGNAL(backgroundDoubleClicked()), this, SIGNAL(doubleClicked()));

    m_opacityEffect = new QGraphicsOpacityEffect(this);
    setGraphicsEffect(m_opacityEffect);
    m_presentationOpacity = m_opacityEffect->opacity();
    m_animation = new QVariantAnimation(this);
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) { setPresentationOpacity(value.toDouble()); });
    initializeAnimation();

    // The bar follows its own window instead of relying on the caller to wire
    // the filter up. This is what makes the same chrome reusable as-is.
    if (m_window)
        m_window->installEventFilter(this);
}

MainTitleBar::~MainTitleBar() {
    delete std::exchange(m_layout, nullptr);
}

void MainTitleBar::createSystemButtons() {
    constexpr int systemButtonWidth = 48;

    m_btnMin = new SystemWindowButton(SystemWindowButton::Role::Minimize, this);
    m_btnMin->setFixedSize(systemButtonWidth, 40);

    m_btnMax = new SystemWindowButton(SystemWindowButton::Role::Maximize, this);
    m_btnMax->setFixedSize(systemButtonWidth, 40);

    m_btnClose = new SystemWindowButton(SystemWindowButton::Role::Close, this);
    m_btnClose->setFixedSize(systemButtonWidth, 40);

    connect(m_btnMin, &SystemWindowButton::clicked, this, &MainTitleBar::minimizeTriggered);
    connect(m_btnMax, &SystemWindowButton::clicked, this, &MainTitleBar::maximizeTriggered);
    connect(m_btnClose, &SystemWindowButton::clicked, this, &MainTitleBar::closeTriggered);
}

void MainTitleBar::setInWindowMenu(const bool inWindow) {
    if (!m_menuView || m_sections.mainMenu == inWindow)
        return;
    m_sections.mainMenu = inWindow;
    m_menuView->setInWindowMenu(inWindow);

    m_layout->setMenuShown(inWindow);
    if (m_quickSlot)
        attachQuickPresentation(m_quickSlot, m_widgetRenderHost);
    updateGeometry();
}

const TitleBarSections &MainTitleBar::sections() const {
    return m_sections;
}

QList<QRect> MainTitleBar::dividerRects() const {
    return m_layout->dividerRects();
}

QSize MainTitleBar::sizeHint() const {
    return m_layout ? m_layout->preferredSize() : QSize();
}

QSize MainTitleBar::minimumSizeHint() const {
    return m_layout ? m_layout->minimumLayoutSize() : QSize();
}

void MainTitleBar::attachQuickPresentation(QQuickItem *slot, QQuickWidget *renderHost) {
    m_quickSlot = slot;
    m_widgetRenderHost = renderHost;
    m_layout->attachQuickPresentation(
        slot, {nullptr, slot && m_menuView ? m_menuView->quickStripWidget() : nullptr,
               m_titleComboBox, m_windowCaption, m_actionButtonsView,
               m_playbackView ? m_playbackView->quickTransportWidget() : nullptr,
               m_btnMin, m_btnMax, m_btnClose});
    updatePresentationWindow();
}

QQuickItem *MainTitleBar::quickTitleBarItem() const {
    return m_layout->rootObject();
}

QQuickItem *MainTitleBar::quickTrafficLightArea() const {
    return m_trafficLightArea ? m_layout->slot(WindowTitleLayout::Traffic) : nullptr;
}

QQuickItem *MainTitleBar::quickSystemButton(SystemWindowButton::Role role) const {
    switch (role) {
        case SystemWindowButton::Role::Minimize:
            return m_layout->quickControl(WindowTitleLayout::Minimize);
        case SystemWindowButton::Role::Maximize:
            return m_layout->quickControl(WindowTitleLayout::Maximize);
        case SystemWindowButton::Role::Close:
            return m_layout->quickControl(WindowTitleLayout::Close);
    }
    return nullptr;
}

QList<QQuickItem *> MainTitleBar::quickInteractiveItems() const {
    QList<QQuickItem *> result;
    for (const auto section : {WindowTitleLayout::Menu, WindowTitleLayout::Selector,
                               WindowTitleLayout::Actions, WindowTitleLayout::Playback}) {
        if (auto *item = m_layout->quickControl(section))
            result.append(item);
    }
    return result;
}

QWidget *MainTitleBar::widgetSystemHitRegion(SystemWindowButton::Role role) {
    switch (role) {
        case SystemWindowButton::Role::Minimize:
            return m_layout->widgetHitRegion(WindowTitleLayout::Minimize);
        case SystemWindowButton::Role::Maximize:
            return m_layout->widgetHitRegion(WindowTitleLayout::Maximize);
        case SystemWindowButton::Role::Close:
            return m_layout->widgetHitRegion(WindowTitleLayout::Close);
    }
    return nullptr;
}

QList<QWidget *> MainTitleBar::widgetInteractiveHitRegions() {
    QList<QWidget *> result;
    for (const auto section : {WindowTitleLayout::Menu, WindowTitleLayout::Selector,
                               WindowTitleLayout::Actions, WindowTitleLayout::Playback}) {
        if (auto *region = m_layout->widgetHitRegion(section))
            result.append(region);
    }
    return result;
}

void MainTitleBar::updatePresentationWindow() {
    if (!m_layout)
        return;
    auto *bar = quickTitleBarItem();
    const bool attached = m_layout->isQuickPresentationAttached();
    setAttribute(Qt::WA_TransparentForMouseEvents, attached);
    setPresentationOpacity(m_presentationOpacity);
    auto *scene = attached ? bar->window() : nullptr;
    auto *surface = scene && !m_widgetRenderHost && TitleBarQuickView::visualWindow(*bar) == scene
                        ? scene : nullptr;
    if (m_menuView) {
        auto *widgetWindow = attached && m_widgetRenderHost ? m_widgetRenderHost->window() : nullptr;
        m_menuView->setMnemonicWindow(widgetWindow ? widgetWindow->windowHandle() : surface);
    }
    if (m_presentationWindow == surface && (surface || m_presentationConnections.isEmpty()))
        return;
    for (const auto &connection : std::as_const(m_presentationConnections))
        disconnect(connection);
    m_presentationConnections.clear();
    m_presentationWindow = surface;
    if (m_menuView)
        m_menuView->setPresentationWindow(surface);
    if (m_playbackView)
        m_playbackView->setPresentationWindow(surface);
    if (!surface) {
        if (m_window) {
            setTitle(m_window->windowTitle());
            if (m_btnMax)
                m_btnMax->setChecked(m_window->isMaximized());
            setActiveStyle(m_window->isActiveWindow());
        }
        return;
    }
    m_presentationConnections.append(connect(surface, &QWindow::activeChanged, this, [this, surface] {
        setActiveStyle(surface->isActive());
    }));
    m_presentationConnections.append(connect(surface, &QWindow::windowTitleChanged, this,
                                             &MainTitleBar::setTitle));
    if (m_btnMax) {
        m_presentationConnections.append(connect(surface, &QWindow::windowStateChanged, this,
                                                  [this, surface] {
            m_btnMax->setChecked(surface->windowStates().testFlag(Qt::WindowMaximized));
        }));
        m_btnMax->setChecked(surface->windowStates().testFlag(Qt::WindowMaximized));
    }
    setTitle(surface->title());
    setActiveStyle(surface->isActive());
}

MainMenuView *MainTitleBar::menuView() const {
    return m_menuView;
}

QWidget *MainTitleBar::trafficLightArea() const {
    return m_trafficLightArea;
}

ActionButtonsView *MainTitleBar::actionButtonsView() const {
    return m_actionButtonsView;
}

PlaybackView *MainTitleBar::playbackView() const {
    return m_playbackView;
}

SystemWindowButton *MainTitleBar::minimizeButton() const {
    return m_btnMin;
}

SystemWindowButton *MainTitleBar::maximizeButton() const {
    return m_btnMax;
}

SystemWindowButton *MainTitleBar::closeButton() const {
    return m_btnClose;
}

TitleBarComboBox *MainTitleBar::titleComboBox() const {
    return m_titleComboBox;
}

void MainTitleBar::setTitle(const QString &title) const {
    if (m_windowCaption)
        m_windowCaption->setTitle(title);
    if (!m_titleComboBox)
        return;
    m_titleComboBox->setTitle(title);
    m_layout->sync();
}

SystemWindowButton *MainTitleBar::systemButtonAt(const QPointF &windowPos) const {
    // Check from the rightmost button so that positions beyond the close
    // button's left edge (the window's last logical pixel column) still
    // resolve to the close button.
    const bool attached = m_layout->isQuickPresentationAttached();
    for (const auto btn : {m_btnClose, m_btnMax, m_btnMin}) {
        if (!btn || (attached ? !btn->rootObject()->isVisible() : btn->isHidden()))
            continue;
        const auto *item = btn->rootObject();
        const QRectF geo(attached ? quickItemWindowOrigin(*item)
                                  : btn->mapTo(m_window, QPointF()),
                         attached ? item->size() : QSizeF(btn->size()));
        const auto windowWidth = m_presentationWindow ? m_presentationWindow->width()
                                                       : m_window->width();
        if (windowPos.y() >= geo.top() && windowPos.y() < geo.bottom() &&
            windowPos.x() >= geo.left() &&
            (windowPos.x() < geo.right() || geo.right() >= windowWidth))
            return btn;
    }
    return nullptr;
}

bool MainTitleBar::eventFilter(QObject *watched, QEvent *event) {
    if (watched != m_window || m_presentationWindow)
        return QWidget::eventFilter(watched, event);

    if (event->type() == QEvent::WinIdChange || event->type() == QEvent::Show) {
        if (m_widgetRenderHost)
            updatePresentationWindow();
    } else if (event->type() == QEvent::WindowTitleChange) {
        setTitle(m_window->windowTitle());
    } else if (event->type() == QEvent::WindowStateChange) {
        auto checked = m_window->isMaximized();
        if (m_btnMax)
            m_btnMax->setChecked(checked);
    } else if (event->type() == QEvent::WindowActivate)
        setActiveStyle(true);
    else if (event->type() == QEvent::WindowDeactivate)
        setActiveStyle(false);

    return QWidget::eventFilter(watched, event);
}

void MainTitleBar::afterSetAnimationEnabled(bool enabled) {
    Q_UNUSED(enabled)
    updateAnimationSettings();
}

void MainTitleBar::afterSetTimeScale(double scale) {
    Q_UNUSED(scale)
    updateAnimationSettings();
}

void MainTitleBar::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && !childAt(event->position().toPoint())) {
        emit doubleClicked();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void MainTitleBar::setActiveStyle(bool active) {
    m_targetActive = active;
    m_animation->stop();
    m_animation->setStartValue(m_presentationOpacity);
    const auto targetOpacity = active ? 1.0 : 0.5;
    const auto duration = getEffectiveAnimationTime(active ? 100 : 300);
    m_animation->setEndValue(targetOpacity);
    m_animation->setDuration(duration);
    if (duration == 0) {
        setPresentationOpacity(targetOpacity);
        return;
    }
    m_animation->start();
}

void MainTitleBar::setPresentationOpacity(qreal opacity) {
    m_presentationOpacity = opacity;
    const bool attached = m_layout && m_layout->isQuickPresentationAttached();
    m_opacityEffect->setOpacity(attached ? 0.0 : opacity);
    if (attached)
        quickTitleBarItem()->setOpacity(opacity);
}

void MainTitleBar::updateAnimationSettings() {
    if (m_animation->state() == QAbstractAnimation::Running)
        setActiveStyle(m_targetActive);
}
