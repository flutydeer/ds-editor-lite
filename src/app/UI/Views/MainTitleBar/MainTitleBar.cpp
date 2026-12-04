#include "MainTitleBar.h"

#include "ActionButtonsView.h"
#include "MainMenuView.h"
#include "PlaybackView.h"
#include "TitleBarItem.h"
#include "TitleBarComboBox.h"
#include "UI/Utils/WindowControlAppearance.h"
#include "WindowTitleLayout.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>
#include <QAction>
#include <QEvent>
#include <QGuiApplication>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QVariantAnimation>
#include <utility>

namespace {
    WindowTitleLayout::Section sectionFor(WindowControl role) {
        switch (role) {
            case WindowControl::Minimize: return WindowTitleLayout::Minimize;
            case WindowControl::Maximize: return WindowTitleLayout::Maximize;
            case WindowControl::Close: return WindowTitleLayout::Close;
        }
        Q_UNREACHABLE_RETURN(WindowTitleLayout::Close);
    }
}

MainTitleBar::MainTitleBar(MainMenuView *menuView, QWindow *owner,
                           const TitleBarSections &sections)
    : QObject(owner), m_owner(owner), m_menuView(menuView), m_sections(sections),
      m_font(QGuiApplication::font()), m_layout(new WindowTitleLayout(*this, m_sections)),
      m_animation(new QVariantAnimation(this)) {
    ObjectContext::bind(this);
    if (m_menuView) {
        m_menuView->bindQuickStrip(*m_layout->createMenuStrip());
        m_menuView->setInWindowMenu(sections.mainMenu);
    }
    if (sections.playback) {
        m_playbackView = new PlaybackView(this);
        m_layout->mountControl(WindowTitleLayout::Playback, *m_playbackView->quickTransportItem());
    }
    if (sections.projectSelector) {
        m_titleComboBox = new TitleBarComboBox(this);
        m_layout->mountControl(WindowTitleLayout::Selector, *m_titleComboBox->rootObject());
    }
    if (sections.documentActions) {
        m_actionButtonsView = new ActionButtonsView(this);
        m_layout->mountControl(WindowTitleLayout::Actions, *m_actionButtonsView->rootObject());
        if (m_menuView)
            connect(m_actionButtonsView, &ActionButtonsView::saveTriggered,
                    m_menuView->actionSave(), &QAction::trigger);
    }
    if (sections.systemButtons)
        createSystemButtons();
    m_layout->setCaptionFont(m_font);
    if (owner)
        setTitle(owner->title());

    auto *item = quickTitleBarItem();
    connect(item, &QQuickItem::windowChanged, this, &MainTitleBar::updatePresentationWindow,
            Qt::QueuedConnection);
    connect(item, SIGNAL(backgroundDoubleClicked()), this, SIGNAL(doubleClicked()));
    connect(item, SIGNAL(minimumWidthChanged()), this, SIGNAL(layoutHintsChanged()));
    connect(item, SIGNAL(preferredForWidthChanged()), this, SIGNAL(layoutHintsChanged()));
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, item,
            [item](const QVariant &value) { item->setOpacity(value.toDouble()); });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &MainTitleBar::refreshSystemButtons);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::languageChanged, this, [this] {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        if (m_actionButtonsView)
            m_actionButtonsView->retranslate();
        if (m_playbackView)
            m_playbackView->retranslate();
        refreshSystemButtons();
    });
    qGuiApp->installEventFilter(this);
    initializeAnimation();
}

MainTitleBar::~MainTitleBar() {
    qGuiApp->removeEventFilter(this);
    m_layout->attachQuickPresentation(nullptr);
    if (m_menuView)
        m_menuView->setPresentationWindow(nullptr);
    if (m_playbackView)
        m_playbackView->setPresentationWindow(nullptr);
}

void MainTitleBar::createSystemButtons() {
    for (const auto role : {WindowControl::Minimize, WindowControl::Maximize, WindowControl::Close}) {
        auto *button = createTitleBarItem(
            QUrl(QStringLiteral("qrc:/ui/SystemWindowButton.qml")), *this,
            {{"checkable", role == WindowControl::Maximize},
             {"closeControl", role == WindowControl::Close}});
        button->setImplicitWidth(48);
        button->setImplicitHeight(40);
        m_layout->mountControl(sectionFor(role), *button);
        connect(button, &QQuickItem::enabledChanged, this, &MainTitleBar::refreshSystemButtons);
    }
    connect(quickSystemButton(WindowControl::Minimize), SIGNAL(activated(bool)), this,
            SIGNAL(minimizeTriggered()), Qt::QueuedConnection);
    connect(quickSystemButton(WindowControl::Maximize), SIGNAL(activated(bool)), this,
            SIGNAL(maximizeTriggered(bool)), Qt::QueuedConnection);
    connect(quickSystemButton(WindowControl::Close), SIGNAL(activated(bool)), this,
            SIGNAL(closeTriggered()), Qt::QueuedConnection);
    refreshSystemButtons();
}

void MainTitleBar::refreshSystemButtons() {
    if (!m_sections.systemButtons)
        return;
    const auto dpr = m_presentationWindow ? m_presentationWindow->devicePixelRatio() : 1;
    for (const auto role : {WindowControl::Minimize, WindowControl::Maximize, WindowControl::Close}) {
        if (auto *button = quickSystemButton(role))
            updateWindowControlAppearance(*button, role, Qt::transparent, dpr);
    }
}

void MainTitleBar::setInWindowMenu(bool inWindow) {
    if (!m_menuView || m_sections.mainMenu == inWindow)
        return;
    m_sections.mainMenu = inWindow;
    m_menuView->setInWindowMenu(inWindow);
    m_layout->setMenuShown(inWindow);
}

void MainTitleBar::setFont(const QFont &font) {
    if (m_font == font)
        return;
    m_font = font;
    m_layout->setCaptionFont(font);
    if (m_titleComboBox)
        m_titleComboBox->setFont(font);
    if (m_menuView)
        m_menuView->setFont(font);
    if (m_playbackView)
        m_playbackView->refreshPopupFont();
}

QList<QRect> MainTitleBar::dividerRects() const { return m_layout->dividerRects(); }
QSize MainTitleBar::sizeHint() const { return m_layout->preferredSize(); }
QSize MainTitleBar::minimumSizeHint() const { return m_layout->minimumLayoutSize(); }
int MainTitleBar::height() const { return qRound(quickTitleBarItem()->implicitHeight()); }
int MainTitleBar::width() const { return qRound(quickTitleBarItem()->width()); }

void MainTitleBar::attachQuickPresentation(QQuickItem *slot) {
    m_layout->attachQuickPresentation(slot);
    updatePresentationWindow();
}

QQuickItem *MainTitleBar::quickTitleBarItem() const {
    return m_layout->rootObject();
}

MainMenuView *MainTitleBar::menuView() const { return m_menuView; }

QQuickItem *MainTitleBar::quickTrafficLightArea() const {
    return m_sections.trafficLightArea ? m_layout->slot(WindowTitleLayout::Traffic) : nullptr;
}

QQuickItem *MainTitleBar::quickSystemButton(WindowControl role) const {
    return m_layout->quickControl(sectionFor(role));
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

void MainTitleBar::setTitle(const QString &title) const {
    m_layout->setCaptionTitle(title);
    if (m_titleComboBox)
        m_titleComboBox->setTitle(title);
}

QQuickItem *MainTitleBar::systemButtonAt(const QPointF &windowPos) const {
    for (const auto role : {WindowControl::Close, WindowControl::Maximize, WindowControl::Minimize}) {
        auto *item = quickSystemButton(role);
        if (!item || !item->window() || !item->isVisible())
            continue;
        QPoint offset;
        QQuickRenderControl::renderWindowFor(item->window(), &offset);
        const QRectF bounds(item->mapToScene(QPointF()) + offset, item->size());
        if (windowPos.y() >= bounds.top() && windowPos.y() < bounds.bottom() &&
            windowPos.x() >= bounds.left() &&
            (windowPos.x() < bounds.right() || bounds.right() >= item->window()->width()))
            return item;
    }
    return nullptr;
}

void MainTitleBar::updatePresentationWindow() {
    auto *scene = quickTitleBarItem()->window();
    auto *surface = scene && !QQuickRenderControl::renderWindowFor(scene) ? scene : nullptr;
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
    auto *window = surface ? surface : m_owner.data();
    if (!window)
        return;
    setTitle(window->title());
    setActiveStyle(window->isActive());
    const auto syncWindowState = [this, window] {
        if (auto *maximize = quickSystemButton(WindowControl::Maximize))
            maximize->setProperty("checked", window->windowStates().testFlag(Qt::WindowMaximized));
        refreshSystemButtons();
    };
    syncWindowState();
    if (surface) {
        m_presentationConnections.append(connect(surface, &QWindow::windowTitleChanged, this,
                                                 &MainTitleBar::setTitle));
        m_presentationConnections.append(connect(surface, &QWindow::activeChanged, this,
                                                 [this, surface] { setActiveStyle(surface->isActive()); }));
        m_presentationConnections.append(connect(surface, &QWindow::windowStateChanged, this,
                                                 syncWindowState));
    }
}

bool MainTitleBar::eventFilter(QObject *watched, QEvent *event) {
    if (watched == qGuiApp && event->type() == QEvent::ApplicationFontChange)
        setFont(QGuiApplication::font());
    if (watched == m_presentationWindow && event->type() == QEvent::DevicePixelRatioChange)
        refreshSystemButtons();
    return QObject::eventFilter(watched, event);
}

void MainTitleBar::setActiveStyle(bool active) {
    m_targetActive = active;
    m_animation->stop();
    m_animation->setStartValue(quickTitleBarItem()->opacity());
    const qreal opacity = active ? 1 : 0.5;
    m_animation->setEndValue(opacity);
    const int duration = getEffectiveAnimationTime(active ? 100 : 300);
    m_animation->setDuration(duration);
    if (duration == 0)
        quickTitleBarItem()->setOpacity(opacity);
    else
        m_animation->start();
}

void MainTitleBar::afterSetAnimationEnabled(bool) { updateAnimationSettings(); }
void MainTitleBar::afterSetTimeScale(double) { updateAnimationSettings(); }

void MainTitleBar::updateAnimationSettings() {
    for (const auto role : {WindowControl::Minimize, WindowControl::Maximize, WindowControl::Close}) {
        if (auto *button = quickSystemButton(role)) {
            button->setProperty("enterDuration", getEffectiveAnimationTime(100));
            button->setProperty("leaveDuration", getEffectiveAnimationTime(300));
        }
    }
    if (m_animation->state() == QAbstractAnimation::Running)
        setActiveStyle(m_targetActive);
}
