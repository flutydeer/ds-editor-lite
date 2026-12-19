#include "MainTitleBar.h"

#include "ActionButtonsView.h"
#include "MainMenuView.h"
#include "PlaybackView.h"
#include "TitleBarItem.h"
#include "TitleBarComboBox.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/Support/ObjectContext.h>
#include <QAction>
#include <QEvent>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QVariantAnimation>
#include <utility>

MainTitleBar::MainTitleBar(MainMenuView *menuView, QWindow *owner,
                           const TitleBarSections &sections)
    : QObject(owner), m_owner(owner), m_menuView(menuView), m_sections(sections),
      m_font(QGuiApplication::font()),
      m_animation(new QVariantAnimation(this)) {
    ObjectContext::bind(this);
    if (m_menuView)
        m_menuView->setInWindowMenu(sections.mainMenu);
    if (sections.playback)
        m_playbackView = new PlaybackView(this);
    if (sections.projectSelector)
        m_titleComboBox = new TitleBarComboBox(this);
    if (sections.documentActions) {
        m_actionButtonsView = new ActionButtonsView(this);
        if (m_menuView)
            connect(m_actionButtonsView, &ActionButtonsView::saveTriggered,
                    m_menuView->actionSave(), &QAction::trigger);
    }
    installEditorQuickIcons(sharedEditorQmlEngine());
    m_root = createTitleBarItem(QUrl(QStringLiteral("qrc:/ui/WindowTitleLayout.qml")), *this, {
        {"controller", QVariant::fromValue(this)},
        {"menuController", QVariant::fromValue(m_menuView.data())},
        {"selectorItem", QVariant::fromValue(m_titleComboBox ? m_titleComboBox->rootObject() : nullptr)},
        {"actionsItem", QVariant::fromValue(m_actionButtonsView ? m_actionButtonsView->rootObject() : nullptr)},
        {"playbackItem", QVariant::fromValue(m_playbackView ? m_playbackView->quickTransportItem() : nullptr)},
        {"leadingMargin", sections.leftMargin},
        {"reserveTrafficLights", sections.trafficLightArea},
        {"iconInset", sections.appIconInset ? 32 : 0},
        {"hasCaption", sections.windowCaption},
        {"captionInset", TitleBarSections::titleTextInset},
        {"hasButtons", sections.systemButtons}
    });
    if (!m_traffic || (menuView && !m_menu) ||
        (sections.systemButtons && (!m_minimize || !m_maximize || !m_close)))
        qFatal("Incomplete window title layout");
    if (m_menuView)
        m_menuView->bindQuickStrip(*m_menu);
    if (owner)
        setTitle(owner->title());

    auto *item = quickTitleBarItem();
    connect(item, &QQuickItem::windowChanged, this, &MainTitleBar::updatePresentationWindow,
            Qt::QueuedConnection);
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, item,
            [item](const QVariant &value) { item->setOpacity(value.toDouble()); });
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::languageChanged, this, [this] {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        if (m_playbackView)
            m_playbackView->retranslate();
    });
    qGuiApp->installEventFilter(this);
    initializeAnimation();
}

MainTitleBar::~MainTitleBar() {
    qGuiApp->removeEventFilter(this);
    m_root->setParentItem(nullptr);
    if (m_menuView)
        m_menuView->setPresentationWindow(nullptr);
    if (m_playbackView)
        m_playbackView->setPresentationWindow(nullptr);
    delete m_root;
}

void MainTitleBar::attachChrome(QQuickItem *traffic, QQuickItem *menu, QQuickItem *minimize,
                                QQuickItem *maximize, QQuickItem *close,
                                const QList<QQuickItem *> &dividers) {
    m_traffic = traffic;
    m_menu = menu;
    m_minimize = minimize;
    m_maximize = maximize;
    m_close = close;
    m_dividers = dividers;
}

void MainTitleBar::updateWidths(qreal minimum, qreal preferred) {
    if (m_minimumWidth == qCeil(minimum) && m_preferredWidth == qCeil(preferred))
        return;
    m_minimumWidth = qCeil(minimum);
    m_preferredWidth = qCeil(preferred);
    emit layoutHintsChanged();
}

void MainTitleBar::setInWindowMenu(bool inWindow) {
    if (!m_menuView || m_sections.mainMenu == inWindow)
        return;
    m_sections.mainMenu = inWindow;
    m_menuView->setInWindowMenu(inWindow);
    emit menuShownChanged();
}

void MainTitleBar::setFont(const QFont &font) {
    if (m_font == font)
        return;
    m_font = font;
    emit captionFontChanged();
    if (m_titleComboBox)
        m_titleComboBox->setFont(font);
    if (m_menuView)
        m_menuView->setFont(font);
    if (m_playbackView)
        m_playbackView->refreshPopupFont();
}

QList<QRect> MainTitleBar::dividerRects() const {
    QList<QRect> result;
    for (auto *item : m_dividers)
        if (item->isVisible())
            result.append(QRect(qRound(item->x()), qRound(item->y()), qRound(item->width()),
                                qRound(item->height())));
    return result;
}

QSize MainTitleBar::sizeHint() const { return {m_preferredWidth, height()}; }
QSize MainTitleBar::minimumSizeHint() const { return {m_minimumWidth, height()}; }
int MainTitleBar::height() const { return qRound(quickTitleBarItem()->implicitHeight()); }
int MainTitleBar::width() const { return qRound(quickTitleBarItem()->width()); }

void MainTitleBar::attachQuickPresentation(QQuickItem *slot) {
    m_root->setParentItem(slot);
    updatePresentationWindow();
}

QQuickItem *MainTitleBar::quickTitleBarItem() const {
    return m_root;
}

MainMenuView *MainTitleBar::menuView() const { return m_menuView; }

QQuickItem *MainTitleBar::quickTrafficLightArea() const {
    return m_sections.trafficLightArea ? m_traffic : nullptr;
}

QQuickItem *MainTitleBar::quickSystemButton(WindowControl role) const {
    switch (role) {
        case WindowControl::Minimize: return m_minimize;
        case WindowControl::Maximize: return m_maximize;
        case WindowControl::Close: return m_close;
    }
    Q_UNREACHABLE_RETURN(nullptr);
}

QList<QQuickItem *> MainTitleBar::quickInteractiveItems() const {
    QList<QQuickItem *> result;
    if (m_menu)
        result.append(m_menu);
    if (m_titleComboBox)
        result.append(m_titleComboBox->rootObject());
    if (m_actionButtonsView)
        result.append(m_actionButtonsView->rootObject());
    if (m_playbackView)
        result.append(m_playbackView->quickTransportItem());
    return result;
}

void MainTitleBar::setTitle(const QString &title) {
    if (m_title == title)
        return;
    m_title = title;
    emit titleChanged();
    if (m_titleComboBox)
        m_titleComboBox->setTitle(title);
}

QQuickItem *MainTitleBar::systemButtonAt(const QPointF &windowPos) const {
    for (const auto role : {WindowControl::Close, WindowControl::Maximize, WindowControl::Minimize}) {
        auto *item = quickSystemButton(role);
        if (!item || !item->window() || !item->isVisible())
            continue;
        const QRectF bounds(item->mapToScene(QPointF()), item->size());
        if (windowPos.y() >= bounds.top() && windowPos.y() < bounds.bottom() &&
            windowPos.x() >= bounds.left() &&
            (windowPos.x() < bounds.right() || bounds.right() >= item->window()->width()))
            return item;
    }
    return nullptr;
}

void MainTitleBar::updatePresentationWindow() {
    auto *surface = quickTitleBarItem()->window();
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
        const bool maximized = window->windowStates().testFlag(Qt::WindowMaximized);
        if (m_maximized != maximized) {
            m_maximized = maximized;
            emit maximizedChanged();
        }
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
    emit motionScaleChanged();
    if (m_animation->state() == QAbstractAnimation::Running)
        setActiveStyle(m_targetActive);
}
