#include "TabPanelTitleBar.h"

#include "Controller/EditorViewController.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Controls/ToolTipFilter.h>

#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QVariantAnimation>

TabPanelTitleBar::TabPanelTitleBar(QObject *parent)
    : QObject(parent), m_hint(new ToolTipFilter(this, 500)),
      m_animation(new QVariantAnimation(this)) {
    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/PanelHeader.qml")));
    m_maximized = appStatus->trackPanelCollapsed;
    m_header = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"panel", QVariant::fromValue(this)}}));
    if (!m_header)
        qFatal("%s", qPrintable(component.errorString()));
    m_header->setParent(this);
    connect(m_header, &QQuickItem::windowChanged, this, [this] {
        updateActivationWindow();
    });
    connect(appStatus, &AppStatus::trackPanelCollapseStateChanged, this, [this](bool value) {
        m_maximized = value;
        emit maximizedChanged();
    });
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_header->setOpacity(value.toReal());
    });
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    initializeAnimation();
}

TabPanelTitleBar::~TabPanelTitleBar() {
    m_animation->stop();
    disconnect(m_activationConnection);
    disconnect(m_header, nullptr, this, nullptr);
    delete m_header;
}

void TabPanelTitleBar::showHint(const QString &label, QQuickItem *source) {
    m_hint->updateHint(label, source);
}

void TabPanelTitleBar::requestDetach() {
    // Reparenting the surface replaces its window. Finish delivering the pointer release first.
    QMetaObject::invokeMethod(this, &TabPanelTitleBar::detachRequested, Qt::QueuedConnection);
}

void TabPanelTitleBar::addTab(const QString &text) {
    const auto row = tabCount();
    m_tabs.insertRow(row);
    setTabText(row, text);
}

int TabPanelTitleBar::tabCount() const { return m_tabs.rowCount(); }

QString TabPanelTitleBar::tabText(int index) const {
    return m_tabs.data(m_tabs.index(index), Qt::DisplayRole).toString();
}

void TabPanelTitleBar::setTabText(int index, const QString &text) {
    m_tabs.setData(m_tabs.index(index), text);
}

int TabPanelTitleBar::currentIndex() const { return m_currentIndex; }

void TabPanelTitleBar::setCurrentIndex(int index) {
    if (index < 0 || index >= tabCount() || index == m_currentIndex)
        return;
    m_currentIndex = index;
    emit currentChanged(index);
}

QSize TabPanelTitleBar::sizeHint() const {
    return {qCeil(m_header->implicitWidth()), qCeil(m_header->implicitHeight())};
}

QSize TabPanelTitleBar::minimumSizeHint() const {
    return {m_header->property("minimumHeaderWidth").toInt(), sizeHint().height()};
}

void TabPanelTitleBar::setToolbarHints(QSize preferred, QSize minimum) {
    if (m_toolbarHint == preferred && m_toolbarMinimum == minimum)
        return;
    m_toolbarHint = preferred;
    m_toolbarMinimum = minimum;
    emit toolbarHintsChanged();
}

void TabPanelTitleBar::setDetachButtonVisible(bool visible) {
    if (m_allowDetach == visible)
        return;
    m_allowDetach = visible;
    emit allowDetachChanged();
}

void TabPanelTitleBar::attachQuickPresentation(QQuickItem *slot) {
    m_header->setParentItem(slot);
}

void TabPanelTitleBar::toggleMaximized() {
    editorViewController->setPanelVisibility(appStatus->trackPanelCollapsed, true);
}

void TabPanelTitleBar::hidePanel() { editorViewController->setPanelVisibility(true, false); }

void TabPanelTitleBar::setDetached(bool detached) {
    if (m_detached == detached)
        return;
    m_detached = detached;
    emit detachedChanged();
    m_hint->cancelHover();
    m_animation->stop();
    m_header->setOpacity(1);
    updateActivationWindow();
}

void TabPanelTitleBar::updateActivationWindow() {
    disconnect(m_activationConnection);
    if (auto *window = m_detached ? m_header->window() : nullptr) {
        m_activationConnection = connect(window, &QWindow::activeChanged, this, [this, window] {
            setActiveStyle(window->isActive());
        });
    }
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
