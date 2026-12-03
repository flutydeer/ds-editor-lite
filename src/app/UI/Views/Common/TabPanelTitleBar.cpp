#include "TabPanelTitleBar.h"

#include "Controller/EditorViewController.h"
#include "Model/AppStatus/AppStatus.h"
#include "SegmentedTabBar.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QQuickItem>
#include <QStackedWidget>
#include <QVariantAnimation>

TabPanelTitleBar::TabPanelTitleBar(QWidget *parent)
    : QWidget(parent), m_tabBar(new SegmentedTabBar(this, SegmentedTabBar::Layout::PanelHeader)),
      m_toolBar(new QStackedWidget(this)), m_hint(new ToolTipFilter(m_tabBar, 500, false, true)),
      m_animation(new QVariantAnimation(this)) {
    setAttribute(Qt::WA_StyledBackground);
    m_header = m_tabBar->quickContent();
    m_toolbarPane = m_header->property("toolbarPane").value<QQuickItem *>();
    m_toolBar->installEventFilter(this);
    for (auto signal : {&QQuickItem::xChanged, &QQuickItem::yChanged, &QQuickItem::widthChanged,
                        &QQuickItem::heightChanged})
        connect(m_toolbarPane, signal, this, &TabPanelTitleBar::placeToolbar);
    connect(m_header, &QQuickItem::implicitWidthChanged, this, &QWidget::updateGeometry);
    connect(m_header, &QQuickItem::implicitHeightChanged, this, &QWidget::updateGeometry);
    // Reparenting the surface replaces its window. Finish delivering the pointer release first.
    connect(m_header, SIGNAL(detachRequested()), this, SIGNAL(detachRequested()), Qt::QueuedConnection);
    connect(m_header, SIGNAL(maximizeRequested()), this, SLOT(toggleMaximized()));
    connect(m_header, SIGNAL(hideRequested()), this, SLOT(hidePanel()));
    connect(m_header, SIGNAL(hintRequested(QString)), this, SLOT(showHint(QString)));
    connect(appStatus, &AppStatus::trackPanelCollapseStateChanged, this, [this](bool value) {
        m_header->setProperty("maximized", value);
    });
    m_header->setProperty("maximized", static_cast<bool>(appStatus->trackPanelCollapsed));
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TabPanelTitleBar::updateTheme);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const auto opacity = value.toReal();
        m_header->setOpacity(opacity);
        if (m_opacityEffect)
            m_opacityEffect->setOpacity(opacity);
    });
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    retranslateUi();
    updateTheme();
    updateToolbarHints();
    initializeAnimation();
}

TabPanelTitleBar::~TabPanelTitleBar() {
    m_animation->stop();
    m_toolBar->removeEventFilter(this);
    disconnect(m_toolbarPane, nullptr, this, nullptr);
    disconnect(m_header, nullptr, this, nullptr);
}

SegmentedTabBar *TabPanelTitleBar::tabBar() const { return m_tabBar; }
QStackedWidget *TabPanelTitleBar::toolBar() const { return m_toolBar; }

QSize TabPanelTitleBar::sizeHint() const { return m_tabBar->sizeHint(); }

QSize TabPanelTitleBar::minimumSizeHint() const {
    return {m_header->property("minimumHeaderWidth").toInt(), sizeHint().height()};
}

void TabPanelTitleBar::updateToolbarHints() {
    m_header->setProperty("toolbarHint", m_toolBar->sizeHint().expandedTo({0, 0}));
    m_header->setProperty("toolbarMinimum", m_toolBar->minimumSizeHint().expandedTo({0, 0}));
    updateGeometry();
}

void TabPanelTitleBar::placeToolbar() {
    m_toolBar->setGeometry(QRect(m_toolbarPane->position().toPoint(),
                                 m_toolbarPane->size().toSize()));
}

void TabPanelTitleBar::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    m_tabBar->setGeometry(rect());
}

void TabPanelTitleBar::setDetachButtonVisible(bool visible) {
    m_header->setProperty("allowDetach", visible);
}

void TabPanelTitleBar::attachQuickPresentation(QQuickItem *slot) {
    m_shared = slot != nullptr;
    m_tabBar->attachQuickPresentation(slot);
    if (m_shared && m_opacityEffect) {
        m_toolBar->setGraphicsEffect(nullptr);
        m_opacityEffect = nullptr;
    }
}

void TabPanelTitleBar::toggleMaximized() {
    editorViewController->setPanelVisibility(appStatus->trackPanelCollapsed, true);
}

void TabPanelTitleBar::hidePanel() { editorViewController->setPanelVisibility(true, false); }

void TabPanelTitleBar::showHint(const QString &text) {
    m_hint->setHovered(false);
    if (!text.isEmpty()) {
        m_hint->setTitle(text);
        m_hint->setHovered(true);
    }
}

void TabPanelTitleBar::setDetached(bool detached) {
    if (m_detached == detached)
        return;
    if (m_detached && window())
        window()->removeEventFilter(this);
    m_detached = detached;
    m_header->setProperty("detached", detached);
    showHint({});
    m_animation->stop();
    m_header->setOpacity(1);
    if (detached) {
        if (!m_shared) {
            m_opacityEffect = new QGraphicsOpacityEffect(m_toolBar);
            m_opacityEffect->setOpacity(1);
            m_toolBar->setGraphicsEffect(m_opacityEffect);
        }
        QMetaObject::invokeMethod(this, [this] {
            if (m_detached && window())
                window()->installEventFilter(this);
        }, Qt::QueuedConnection);
    } else {
        m_toolBar->setGraphicsEffect(nullptr);
        m_opacityEffect = nullptr;
    }
}

void TabPanelTitleBar::updateTheme() {
    const auto *theme = ThemeManager::instance();
    m_header->setProperty("hoverFill", theme->semanticColor(QStringLiteral("control.fill.hover")));
    m_header->setProperty("pressedFill", theme->semanticColor(QStringLiteral("control.fill.pressed")));
    m_header->setProperty("checkedFill", theme->semanticColor(QStringLiteral("selection.fill")));
    m_header->setProperty("checkedHoverFill",
                          theme->semanticColor(QStringLiteral("selection.hoverFill")));
    m_header->setProperty("iconColor", m_iconColor);
    m_header->setProperty("disabledIconColor", m_iconDisabledColor);
    m_header->setProperty("checkedIconColor", m_iconOnColor);
    m_header->setProperty("disabledCheckedIconColor", m_iconOnDisabledColor);
}

QColor TabPanelTitleBar::iconColor() const { return m_iconColor; }
void TabPanelTitleBar::setIconColor(const QColor &color) {
    m_iconColor = color;
    if (m_header)
        m_header->setProperty("iconColor", color);
}
QColor TabPanelTitleBar::iconDisabledColor() const { return m_iconDisabledColor; }
void TabPanelTitleBar::setIconDisabledColor(const QColor &color) {
    m_iconDisabledColor = color;
    if (m_header)
        m_header->setProperty("disabledIconColor", color);
}
QColor TabPanelTitleBar::iconOnColor() const { return m_iconOnColor; }
void TabPanelTitleBar::setIconOnColor(const QColor &color) {
    m_iconOnColor = color;
    if (m_header)
        m_header->setProperty("checkedIconColor", color);
}
QColor TabPanelTitleBar::iconOnDisabledColor() const { return m_iconOnDisabledColor; }
void TabPanelTitleBar::setIconOnDisabledColor(const QColor &color) {
    m_iconOnDisabledColor = color;
    if (m_header)
        m_header->setProperty("disabledCheckedIconColor", color);
}

bool TabPanelTitleBar::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_toolBar && event->type() == QEvent::LayoutRequest)
        updateToolbarHints();
    if (m_detached && watched == window()) {
        if (event->type() == QEvent::WindowActivate)
            setActiveStyle(true);
        else if (event->type() == QEvent::WindowDeactivate)
            setActiveStyle(false);
    }
    return QWidget::eventFilter(watched, event);
}

void TabPanelTitleBar::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        retranslateUi();
}

void TabPanelTitleBar::retranslateUi() {
    m_header->setProperty("detachLabel", tr("Detach to window"));
    m_header->setProperty("maximizeLabel", tr("Maximize or restore"));
    m_header->setProperty("hideLabel", tr("Hide"));
}

void TabPanelTitleBar::afterSetAnimationEnabled(bool) { updateAnimationSettings(); }
void TabPanelTitleBar::afterSetTimeScale(double) { updateAnimationSettings(); }

void TabPanelTitleBar::setActiveStyle(bool active) {
    if (!m_detached)
        return;
    m_targetActive = active;
    m_animation->stop();
    m_animation->setStartValue(m_header->opacity());
    m_animation->setEndValue(active ? 1.0 : 0.5);
    m_animation->setDuration(getEffectiveAnimationTime(active ? 100 : 300));
    m_animation->start();
}

void TabPanelTitleBar::updateAnimationSettings() {
    if (m_animation->state() == QAbstractAnimation::Running)
        setActiveStyle(m_targetActive);
}
