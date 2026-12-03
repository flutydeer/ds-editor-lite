#include "SegmentedTabBar.h"

#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>

#include <QEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QQuickItem>

SegmentedTabBar::SegmentedTabBar(QWidget *parent, Layout layout) : QQuickWidget(parent) {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFocusPolicy(Qt::TabFocus);
    setResizeMode(SizeRootObjectToView);
    const QVariantMap properties{{"tabs", QVariant::fromValue(&m_tabs)}, {"controlFont", font()}};
    if (layout == Layout::PanelHeader) {
        installEditorQuickIcons(*engine());
        m_presentation = new QuickWidgetPresentation(
            *this, QUrl(QStringLiteral("qrc:/ui/PanelHeader.qml")), properties);
    } else {
        setInitialProperties(properties);
        setSource(QUrl(QStringLiteral("qrc:/ui/SegmentedTabs.qml")));
    }
    auto *bar = quickContent();
    if (!bar)
        qFatal("The segmented tab bar could not be loaded");
    m_strip = layout == Layout::PanelHeader ? bar->property("tabStrip").value<QQuickItem *>() : bar;
    if (m_presentation) {
        addEmbeddedQuickWidgetBackground(*this, *bar, [bar](QPointF offset) {
            bar->setProperty("sceneOffset", offset);
        });
        connect(bar, &QQuickItem::windowChanged, bar, [bar] {
            bar->setProperty("sceneOffset", quickRenderWindowOffset(*bar));
        });
    } else {
        addQuickWidgetBackground(*this, *bar, [bar](QPointF origin) {
            bar->setProperty("windowOrigin", origin);
        });
    }
    connect(m_strip, SIGNAL(currentIndexChanged()), this, SLOT(selectionChanged()));
    connect(bar, &QQuickItem::implicitWidthChanged, this, &QWidget::updateGeometry);
    connect(bar, &QQuickItem::implicitHeightChanged, this, &QWidget::updateGeometry);
    if (auto *theme = ThemeManager::instance())
        connect(theme, &ThemeManager::themeChanged, this, &SegmentedTabBar::updateAppearance);
    updateAppearance();
}

QQuickItem *SegmentedTabBar::quickContent() const {
    return m_presentation ? m_presentation->content() : rootObject();
}

void SegmentedTabBar::attachQuickPresentation(QQuickItem *slot) {
    if (m_presentation)
        m_presentation->attach(slot);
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

int SegmentedTabBar::currentIndex() const { return m_strip->property("currentIndex").toInt(); }

void SegmentedTabBar::setCurrentIndex(int index) {
    if (index >= 0 && index < count())
        m_strip->setProperty("currentIndex", index);
}

void SegmentedTabBar::selectionChanged() { emit currentChanged(currentIndex()); }

QQuickItem *SegmentedTabBar::tabAt(int index) const {
    QQuickItem *segment = nullptr;
    QMetaObject::invokeMethod(m_strip, "tabAt", qReturnArg(segment), index);
    return segment;
}

QRect SegmentedTabBar::tabRect(int index) const {
    auto *segment = tabAt(index);
    return segment ? segment->mapRectToItem(quickContent(), segment->boundingRect()).toRect() : QRect{};
}

QSize SegmentedTabBar::sizeHint() const {
    auto *bar = quickContent();
    return bar ? QSize(qCeil(bar->implicitWidth()), qCeil(bar->implicitHeight())) : QSize();
}

QSize SegmentedTabBar::minimumSizeHint() const { return sizeHint(); }

void SegmentedTabBar::focusInEvent(QFocusEvent *event) {
    QQuickWidget::focusInEvent(event);
    if (auto *selected = tabAt(currentIndex()))
        selected->forceActiveFocus(event->reason());
}

void SegmentedTabBar::keyPressEvent(QKeyEvent *event) {
    // A native popup can retain the keyboard grab while its embedded Quick window is inactive.
    if (window()->windowType() == Qt::Popup && event->modifiers() == Qt::NoModifier &&
        (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right)) {
        QMetaObject::invokeMethod(m_strip, "step", event->key() == Qt::Key_Right ? 1 : -1);
        event->accept();
        return;
    }
    QQuickWidget::keyPressEvent(event);
}

void SegmentedTabBar::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::StyleChange || event->type() == QEvent::ParentChange)
        updateAppearance();
}

void SegmentedTabBar::updateAppearance() {
    auto *bar = m_strip;
    if (!bar)
        return;
    const auto color = [&](const QString &token, QPalette::ColorRole fallback) {
        const auto *theme = ThemeManager::instance();
        const auto resolved = theme ? theme->semanticColor(token) : QColor{};
        return resolved.isValid() ? resolved : palette().color(fallback);
    };
    quickContent()->setProperty("controlFont", font());
    bar->setProperty("restFill", color(QStringLiteral("accent.subtle"), QPalette::Button));
    bar->setProperty("hoverFill", color(QStringLiteral("control.fill.hover"), QPalette::Midlight));
    bar->setProperty("checkedFill", color(QStringLiteral("selection.fill"), QPalette::Highlight));
    bar->setProperty("ink", color(QStringLiteral("text.primary"), QPalette::ButtonText));
    bar->setProperty("checkedInk", color(QStringLiteral("text.accent"), QPalette::HighlightedText));
    const auto surface = window()->windowType() == Qt::Popup ? QStringLiteral("surface.popup")
                                                             : QStringLiteral("surface.panel");
    bar->setProperty("underlyingColor", color(surface, QPalette::Window));
}
