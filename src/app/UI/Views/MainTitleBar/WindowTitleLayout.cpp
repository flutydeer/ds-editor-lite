#include "WindowTitleLayout.h"
#include "TitleBarQuickView.h"
#include "TitleBarSections.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QEvent>
#include <QCoreApplication>
#include <QQmlListReference>
#include <QQuickItem>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QWidgetItem>
#include <utility>

namespace {
    constexpr std::array<const char *, WindowTitleLayout::SectionCount> names{
        "traffic",  "menu",     "selector", "caption", "actions",
        "playback", "minimize", "maximize", "close"};
}

WindowTitleLayout::WindowTitleLayout(QWidget &host, const TitleBarSections &plan,
                                     const Widgets &widgets)
    : QQuickWidget(&host), m_menuShown(plan.mainMenu) {
    setObjectName(QStringLiteral("windowTitleLayout"));
    setResizeMode(SizeRootObjectToView);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setSource(QUrl(QStringLiteral("qrc:/ui/WindowTitleLayout.qml")));
    auto *bar = rootObject();
    if (!bar)
        qFatal("The window title layout could not be loaded");
    bar->setProperty("leadingMargin", plan.leftMargin);
    bar->setProperty("iconInset", plan.appIconInset ? 32 : 0);
    for (size_t i = 0; i < widgets.size(); ++i) {
        const auto slot = QByteArray(names[i]) + "Slot";
        m_slots[i] = bar->property(slot.constData()).value<QQuickItem *>();
        if (auto *widget = widgets[i]) {
            m_widgets[i] = widget;
            if (i != Menu || m_menuShown) {
                if (widget->parentWidget() != &host)
                    widget->setParent(&host);
                widget->show();
            }
            widget->installEventFilter(this);
        }
    }
    const auto themeChanged = [bar] {
        bar->setProperty("dividerColor",
                         ThemeManager::instance()->semanticColor(QStringLiteral("border.subtle")));
    };
    themeChanged();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, bar, themeChanged);
    TitleBarQuickView::addWidgetBackground(*this, *bar);
    setGeometry(host.rect());
    lower();
    host.installEventFilter(this);
    sync();
}

WindowTitleLayout::~WindowTitleLayout() {
    m_updating = true;
    restoreWidgetPresentation();
    if (auto *host = parentWidget())
        host->removeEventFilter(this);
    for (const auto &widget : m_widgets)
        if (widget)
            widget->removeEventFilter(this);
}

void WindowTitleLayout::Attachment::moveTo(QQuickWidget &source, QQuickItem &parent) {
    view = &source;
    auto *item = source.rootObject();
    widgetParent = item->parentItem();
    widgetPosition = item->position();
    resizeMode = source.resizeMode();
    widgetSizePolicy = source.sizePolicy();
    widgetWasHidden = source.isHidden();
    auto parkedPolicy = widgetSizePolicy;
    parkedPolicy.setRetainSizeWhenHidden(true);
    source.setSizePolicy(parkedPolicy);
    source.setResizeMode(SizeViewToRootObject);
    item->setParentItem(&parent);
    item->setPosition({});
    source.hide();
}

void WindowTitleLayout::Attachment::restore() {
    if (view && view->rootObject()) {
        view->rootObject()->setParentItem(widgetParent);
        view->rootObject()->setPosition(widgetPosition);
        view->setResizeMode(resizeMode);
        view->setSizePolicy(widgetSizePolicy);
        view->setVisible(!widgetWasHidden);
    }
    view.clear();
    widgetParent.clear();
}

void WindowTitleLayout::attachQuickPresentation(QQuickItem *parent, const QuickViews &views) {
    {
        const QScopedValueRollback guard(m_updating, true);
        if (!m_attached || m_quickParent != parent) {
            restoreWidgetPresentation();
            if (parent) {
                m_attached = true;
                m_quickParent = parent;
                rootObject()->setProperty("attached", true);
                m_barAttachment.moveTo(*this, *parent);
                m_connections.append(connect(parent, &QQuickItem::widthChanged, this,
                                             &WindowTitleLayout::resizeQuickPresentation));
                m_connections.append(connect(parent, &QQuickItem::heightChanged, this,
                                             &WindowTitleLayout::resizeQuickPresentation));
                m_connections.append(connect(parent, &QQuickItem::windowChanged, this,
                                             &WindowTitleLayout::resizeQuickPresentation));
                m_connections.append(connect(parent, &QObject::destroyed, this,
                                             &WindowTitleLayout::restoreWidgetPresentation));
            }
        }
        if (m_attached) {
            attachQuickViews(views);
            resizeQuickPresentation();
        }
    }
    sync();
}

void WindowTitleLayout::attachQuickViews(const QuickViews &views) {
    auto *bar = rootObject();
    for (size_t i = 0; i < views.size(); ++i) {
        auto &control = m_controls[i];
        if (control.view == views[i])
            continue;
        if (auto *item = quickControl(Section(i)))
            QMetaObject::invokeMethod(bar, "releaseSceneOrigin", Q_ARG(QQuickItem *, item));
        control.restore();
        if (!views[i] || !views[i]->rootObject())
            continue;
        control.moveTo(*views[i], *m_slots[i]);
        QMetaObject::invokeMethod(bar, "followSceneOrigin",
                                  Q_ARG(QQuickItem *, views[i]->rootObject()));
    }
}

QQuickItem *WindowTitleLayout::quickControl(Section section) const {
    const auto *view = m_controls[section].view.data();
    return view ? view->rootObject() : nullptr;
}

QWidget *WindowTitleLayout::widgetHitRegion(Section section) {
    if (auto *region = m_hitRegions[section].data())
        return region;
    auto *original = m_widgets[section].data();
    if (!original || !m_attached || m_controls[section].view.data() != original)
        return original;
    auto *region = new QWidget(parentWidget());
    region->setAttribute(Qt::WA_TransparentForMouseEvents);
    region->setFocusPolicy(Qt::NoFocus);
    m_hitRegions[section] = region;
    sync();
    return region;
}

void WindowTitleLayout::resizeQuickPresentation() {
    if (!m_quickParent)
        return;
    rootObject()->setProperty("renderOffset", quickRenderWindowOffset(*rootObject()));
    rootObject()->setSize(m_quickParent->size());
    sync();
}

void WindowTitleLayout::restoreWidgetPresentation() {
    if (!m_attached)
        return;
    const QScopedValueRollback guard(m_updating, true);
    for (const auto &connection : std::as_const(m_connections))
        disconnect(connection);
    m_connections.clear();
    m_attached = false;
    m_quickParent.clear();
    attachQuickViews({});
    rootObject()->setOpacity(1);
    rootObject()->setProperty("attached", false);
    m_barAttachment.restore();
    if (auto *host = parentWidget())
        setGeometry(host->rect());
}

void WindowTitleLayout::setMenuShown(bool shown) {
    m_menuShown = shown;
    if (shown && m_widgets[Menu] && m_widgets[Menu]->parentWidget() != parentWidget()) {
        m_widgets[Menu]->setParent(parentWidget());
        m_widgets[Menu]->show();
    }
    sync();
}

void WindowTitleLayout::sync() {
    if (m_updating)
        return;
    const QScopedValueRollback guard(m_updating, true);
    auto *bar = rootObject();
    QVariantMap hints;
    bar->setProperty("mirrored", parentWidget()->layoutDirection() == Qt::RightToLeft);
    for (size_t i = 0; i < m_widgets.size(); ++i) {
        auto *widget = m_widgets[i].data();
        if (!widget)
            continue;
        QWidgetItem item(widget);
        const auto &control = m_controls[i];
        const bool shown = control.view.data() == widget ? !control.widgetWasHidden
                                                        : !widget->isHidden();
        hints.insert(QString::fromLatin1(names[i]),
                     QVariantMap{
                         {"shown",         (i != Menu || m_menuShown) && shown},
                         {"minimum",       item.minimumSize().width()                       },
                         {"preferred",     item.sizeHint().width()                          },
                         {"maximumHeight", item.maximumSize().height()                      }
        });
    }
    const bool changed = m_hints != hints;
    if (changed) {
        m_hints = hints;
        bar->setProperty("hints", hints);
    }
    for (size_t i = 0; i < m_widgets.size(); ++i) {
        const auto *slot = m_slots[i];
        const bool present = m_widgets[i] && slot->property("present").toBool();
        if (m_hitRegions[i])
            m_hitRegions[i]->setVisible(present);
        if (!present)
            continue;
        auto *widget = m_widgets[i].data();
        const auto oldSize = widget->size();
        QWidgetItem item(widget);
        item.setGeometry(QRect(qRound(slot->x()), qRound(slot->y()), qRound(slot->width()),
                               qRound(slot->height())));
        if (i == Menu && m_attached && !widget->isVisible() && widget->size() != oldSize) {
            // The menu still uses QMenuBar's style metrics while its contents are in Quick.
            QResizeEvent resized(widget->size(), oldSize);
            QCoreApplication::sendEvent(widget, &resized);
        }
        if (auto *control = quickControl(Section(i)))
            control->setSize(slot->size());
        if (m_hitRegions[i])
            m_hitRegions[i]->setGeometry(widget->geometry());
    }
    if (changed)
        parentWidget()->updateGeometry();
}

bool WindowTitleLayout::eventFilter(QObject *watched, QEvent *event) {
    if (!m_updating && rootObject()) {
        if (watched == parentWidget() && event->type() == QEvent::Resize) {
            if (!m_attached)
                setGeometry(parentWidget()->rect());
            sync();
        } else if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show ||
                   event->type() == QEvent::Hide || event->type() == QEvent::StyleChange ||
                   event->type() == QEvent::FontChange ||
                   event->type() == QEvent::LayoutDirectionChange) {
            sync();
        }
    }
    return QQuickWidget::eventFilter(watched, event);
}

QSize WindowTitleLayout::preferredSize() const {
    const auto *bar = rootObject();
    return QSize(qCeil(bar->property("preferredForWidth").toReal()), qCeil(bar->implicitHeight()));
}

QSize WindowTitleLayout::minimumLayoutSize() const {
    const auto *bar = rootObject();
    return QSize(qCeil(bar->property("minimumWidth").toReal()), qCeil(bar->implicitHeight()));
}

QList<QRect> WindowTitleLayout::dividerRects() const {
    QList<QRect> result;
    const QQmlListReference dividers(rootObject(), "dividers");
    for (qsizetype i = 0; i < dividers.count(); ++i) {
        const auto *item = qobject_cast<QQuickItem *>(dividers.at(i));
        if (item && item->isVisible())
            result.append(QRect(qRound(item->x()), qRound(item->y()), qRound(item->width()),
                                qRound(item->height())));
    }
    return result;
}
