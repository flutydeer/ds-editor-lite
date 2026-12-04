#include "TabPanelTitleBar.h"

#include "Controller/EditorViewController.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "SegmentedTabBar.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QEvent>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QVariantAnimation>

TabPanelTitleBar::TabPanelTitleBar(QWidget *parent)
    : QWidget(parent), m_hint(new ToolTipFilter(this, 500, false, true)),
      m_animation(new QVariantAnimation(this)) {
    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/PanelHeader.qml")));
    m_header = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"tabs", QVariant::fromValue(&m_tabs)}, {"controlFont", font()}}));
    if (!m_header)
        qFatal("%s", qPrintable(component.errorString()));
    m_header->setParent(this);
    m_tabStrip = m_header->property("tabStrip").value<QQuickItem *>();
    m_toolbarPane = m_header->property("toolbarPane").value<QQuickItem *>();
    connect(m_header, &QQuickItem::windowChanged, this, [this] {
        m_header->setProperty("sceneOffset", quickRenderWindowOffset(*m_header));
        updateActivationWindow();
    });
    connect(m_tabStrip, SIGNAL(currentIndexChanged()), this, SLOT(selectionChanged()));
    // Reparenting the surface replaces its window. Finish delivering the pointer release first.
    connect(m_header, SIGNAL(detachRequested()), this, SIGNAL(detachRequested()), Qt::QueuedConnection);
    connect(m_header, SIGNAL(maximizeRequested()), this, SLOT(toggleMaximized()));
    connect(m_header, SIGNAL(hideRequested()), this, SLOT(hidePanel()));
    connect(m_header, SIGNAL(hintRequested(QString,QQuickItem*)), this,
            SLOT(showHint(QString,QQuickItem*)));
    connect(appStatus, &AppStatus::trackPanelCollapseStateChanged, this, [this](bool value) {
        m_header->setProperty("maximized", value);
    });
    m_header->setProperty("maximized", static_cast<bool>(appStatus->trackPanelCollapsed));
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TabPanelTitleBar::updateTheme);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_header->setOpacity(value.toReal());
    });
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    retranslateUi();
    updateTheme();
    initializeAnimation();
}

TabPanelTitleBar::~TabPanelTitleBar() {
    m_animation->stop();
    disconnect(m_activationConnection);
    disconnect(m_tabStrip, nullptr, this, nullptr);
    disconnect(m_header, nullptr, this, nullptr);
    delete m_header;
}

void TabPanelTitleBar::addTab(const QString &text) {
    const auto row = tabCount();
    m_tabs.insertRow(row);
    setTabText(row, text);
    if (currentIndex() < 0)
        setCurrentIndex(row);
}

int TabPanelTitleBar::tabCount() const { return m_tabs.rowCount(); }

QString TabPanelTitleBar::tabText(int index) const {
    return m_tabs.data(m_tabs.index(index), Qt::DisplayRole).toString();
}

void TabPanelTitleBar::setTabText(int index, const QString &text) {
    m_tabs.setData(m_tabs.index(index), text);
}

QRect TabPanelTitleBar::tabRect(int index) const {
    QQuickItem *tab = nullptr;
    QMetaObject::invokeMethod(m_tabStrip, "tabAt", qReturnArg(tab), index);
    return tab ? tab->mapRectToItem(m_header, tab->boundingRect()).toRect() : QRect{};
}

int TabPanelTitleBar::currentIndex() const { return m_tabStrip->property("currentIndex").toInt(); }

void TabPanelTitleBar::setCurrentIndex(int index) {
    if (index >= 0 && index < tabCount())
        m_tabStrip->setProperty("currentIndex", index);
}

void TabPanelTitleBar::selectionChanged() { emit currentChanged(currentIndex()); }

QSize TabPanelTitleBar::sizeHint() const {
    return {qCeil(m_header->implicitWidth()), qCeil(m_header->implicitHeight())};
}

QSize TabPanelTitleBar::minimumSizeHint() const {
    return {m_header->property("minimumHeaderWidth").toInt(), sizeHint().height()};
}

void TabPanelTitleBar::setToolbarHints(QSize preferred, QSize minimum) {
    m_header->setProperty("toolbarHint", preferred);
    m_header->setProperty("toolbarMinimum", minimum);
}

void TabPanelTitleBar::setDetachButtonVisible(bool visible) {
    m_header->setProperty("allowDetach", visible);
}

void TabPanelTitleBar::attachQuickPresentation(QQuickItem *slot) {
    m_header->setParentItem(slot);
}

void TabPanelTitleBar::toggleMaximized() {
    editorViewController->setPanelVisibility(appStatus->trackPanelCollapsed, true);
}

void TabPanelTitleBar::hidePanel() { editorViewController->setPanelVisibility(true, false); }

void TabPanelTitleBar::showHint(const QString &text, QQuickItem *source) {
    m_hint->setHovered(false);
    if (!text.isEmpty()) {
        m_hint->setTitle(text);
        m_hint->setHovered(true, source);
    }
}

void TabPanelTitleBar::setDetached(bool detached) {
    if (m_detached == detached)
        return;
    m_detached = detached;
    m_header->setProperty("detached", detached);
    showHint({}, nullptr);
    m_animation->stop();
    m_header->setOpacity(1);
    updateActivationWindow();
}

void TabPanelTitleBar::updateTheme() {
    if (!m_header)
        return;
    const auto *theme = ThemeManager::instance();
    m_header->setProperty("controlFont", font());
    setSegmentedTabColors(*m_tabStrip, palette(), false);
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

void TabPanelTitleBar::updateActivationWindow() {
    disconnect(m_activationConnection);
    if (auto *window = m_detached ? m_header->window() : nullptr) {
        m_activationConnection = connect(window, &QWindow::activeChanged, this, [this, window] {
            setActiveStyle(window->isActive());
        });
    }
}

void TabPanelTitleBar::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        retranslateUi();
    if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::StyleChange)
        updateTheme();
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
