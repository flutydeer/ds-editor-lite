#include "MainTitleBar.h"

#include "ActionButtonsView.h"
#include "MainMenuView.h"
#include "PlaybackView.h"
#include "TitleBarComboBox.h"
#include "WindowCaptionHost.h"
#include "WindowTitleLayout.h"
#include "UI/Views/MainTitleBar/SystemWindowButton.h"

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

    m_opacityEffect = new QGraphicsOpacityEffect(this);
    setGraphicsEffect(m_opacityEffect);
    m_animation = new QVariantAnimation(this);
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) { m_opacityEffect->setOpacity(value.toDouble()); });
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
    for (const auto btn : {m_btnClose, m_btnMax, m_btnMin}) {
        if (!btn || btn->isHidden())
            continue;
        const QRect geo(btn->mapTo(m_window, QPoint(0, 0)), btn->size());
        if (windowPos.y() >= geo.top() && windowPos.y() < geo.bottom() &&
            windowPos.x() >= geo.left() &&
            (windowPos.x() < geo.right() + 1 || geo.right() >= m_window->width() - 1))
            return btn;
    }
    return nullptr;
}

bool MainTitleBar::eventFilter(QObject *watched, QEvent *event) {
    if (watched != m_window)
        return QWidget::eventFilter(watched, event);

    if (event->type() == QEvent::WindowTitleChange) {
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
    m_animation->setStartValue(m_opacityEffect->opacity());
    const auto targetOpacity = active ? 1.0 : 0.5;
    const auto duration = getEffectiveAnimationTime(active ? 100 : 300);
    m_animation->setEndValue(targetOpacity);
    m_animation->setDuration(duration);
    if (duration == 0) {
        m_opacityEffect->setOpacity(targetOpacity);
        return;
    }
    m_animation->start();
}

void MainTitleBar::updateAnimationSettings() {
    if (m_animation->state() == QAbstractAnimation::Running)
        setActiveStyle(m_targetActive);
}
