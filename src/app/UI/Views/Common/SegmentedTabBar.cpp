#include "SegmentedTabBar.h"

#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Theme/ThemeManager.h>

#include <QEvent>
#include <QFocusEvent>
#include <QQuickItem>

SegmentedTabBar::SegmentedTabBar(QWidget *parent) : QQuickWidget(parent) {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFocusPolicy(Qt::TabFocus);
    setResizeMode(SizeRootObjectToView);
    setInitialProperties({{"tabs", QVariant::fromValue(&m_tabs)}, {"controlFont", font()}});
    setSource(QUrl(QStringLiteral("qrc:/ui/SegmentedTabs.qml")));
    auto *bar = rootObject();
    if (!bar)
        qFatal("The segmented tab bar could not be loaded");
    addQuickWidgetBackground(*this, *bar, [bar](QPointF origin) {
        bar->setProperty("windowOrigin", origin);
    });
    connect(bar, SIGNAL(currentIndexChanged()), this, SLOT(selectionChanged()));
    connect(bar, &QQuickItem::implicitWidthChanged, this, &QWidget::updateGeometry);
    connect(bar, &QQuickItem::implicitHeightChanged, this, &QWidget::updateGeometry);
    if (auto *theme = ThemeManager::instance())
        connect(theme, &ThemeManager::themeChanged, this, &SegmentedTabBar::updateAppearance);
    updateAppearance();
}

int SegmentedTabBar::addTab(const QString &text) {
    const auto index = count();
    m_tabs.insertRow(index);
    setTabText(index, text);
    if (currentIndex() < 0)
        setCurrentIndex(index);
    return index;
}

int SegmentedTabBar::count() const { return m_tabs.rowCount(); }

QString SegmentedTabBar::tabText(int index) const {
    return m_tabs.data(m_tabs.index(index), Qt::DisplayRole).toString();
}

void SegmentedTabBar::setTabText(int index, const QString &text) {
    m_tabs.setData(m_tabs.index(index), text);
}

int SegmentedTabBar::currentIndex() const { return rootObject()->property("currentIndex").toInt(); }

void SegmentedTabBar::setCurrentIndex(int index) {
    if (index >= 0 && index < count())
        rootObject()->setProperty("currentIndex", index);
}

void SegmentedTabBar::selectionChanged() { emit currentChanged(currentIndex()); }

QQuickItem *SegmentedTabBar::tabAt(int index) const {
    QQuickItem *segment = nullptr;
    QMetaObject::invokeMethod(rootObject(), "tabAt", qReturnArg(segment), index);
    return segment;
}

QRect SegmentedTabBar::tabRect(int index) const {
    auto *segment = tabAt(index);
    return segment ? segment->mapRectToItem(rootObject(), segment->boundingRect()).toRect() : QRect{};
}

QSize SegmentedTabBar::sizeHint() const {
    auto *bar = rootObject();
    return bar ? QSize(qCeil(bar->implicitWidth()), qCeil(bar->implicitHeight())) : QSize();
}

QSize SegmentedTabBar::minimumSizeHint() const { return sizeHint(); }

void SegmentedTabBar::focusInEvent(QFocusEvent *event) {
    QQuickWidget::focusInEvent(event);
    if (auto *selected = tabAt(currentIndex()))
        selected->forceActiveFocus(event->reason());
}

void SegmentedTabBar::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::StyleChange || event->type() == QEvent::ParentChange)
        updateAppearance();
}

void SegmentedTabBar::updateAppearance() {
    auto *bar = rootObject();
    if (!bar)
        return;
    const auto color = [&](const QString &token, QPalette::ColorRole fallback) {
        const auto *theme = ThemeManager::instance();
        const auto resolved = theme ? theme->semanticColor(token) : QColor{};
        return resolved.isValid() ? resolved : palette().color(fallback);
    };
    bar->setProperty("controlFont", font());
    bar->setProperty("restFill", color(QStringLiteral("accent.subtle"), QPalette::Button));
    bar->setProperty("hoverFill", color(QStringLiteral("control.fill.hover"), QPalette::Midlight));
    bar->setProperty("checkedFill", color(QStringLiteral("selection.fill"), QPalette::Highlight));
    bar->setProperty("ink", color(QStringLiteral("text.primary"), QPalette::ButtonText));
    bar->setProperty("checkedInk", color(QStringLiteral("text.accent"), QPalette::HighlightedText));
    const auto surface = window()->windowType() == Qt::Popup ? QStringLiteral("surface.popup")
                                                             : QStringLiteral("surface.panel");
    bar->setProperty("underlyingColor", color(surface, QPalette::Window));
}
