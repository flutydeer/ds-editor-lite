#include "WindowTitleLayout.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "TitleBarSections.h"
#include "MainMenuView.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QEvent>
#include <QCoreApplication>
#include <QQmlListReference>
#include <QQmlComponent>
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
                                     const Widgets &widgets, const QuickViews &views)
    : QObject(&host), m_host(host), m_menuShown(plan.mainMenu), m_updating(true) {
    QQmlComponent component(&sharedEditorQmlEngine(),
                            QUrl(QStringLiteral("qrc:/ui/WindowTitleLayout.qml")));
    m_root = qobject_cast<QQuickItem *>(component.create());
    auto *bar = m_root;
    if (!bar)
        qFatal("The window title layout could not be loaded: %s", qPrintable(component.errorString()));
    bar->setParent(this);
    bar->setSize(host.size());
    bar->setProperty("leadingMargin", plan.leftMargin);
    bar->setProperty("reserveTrafficLights", plan.trafficLightArea);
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
        if (auto *view = views[i]) {
            auto *item = view->rootObject();
            auto policy = view->sizePolicy();
            policy.setRetainSizeWhenHidden(true);
            view->setSizePolicy(policy);
            view->setResizeMode(QQuickWidget::SizeViewToRootObject);
            item->setParentItem(m_slots[i]);
            item->setPosition({});
            view->hide();
            m_controls[i] = item;
            QMetaObject::invokeMethod(bar, "followSceneOrigin", Q_ARG(QQuickItem *, item));
        }
    }
    if (plan.windowCaption) {
        QQuickItem *caption = nullptr;
        QMetaObject::invokeMethod(bar, "createCaption", Q_RETURN_ARG(QQuickItem *, caption),
                                  Q_ARG(int, TitleBarSections::titleTextInset));
        if (!caption)
            qFatal("The title bar could not create its window caption");
        m_controls[Caption] = caption;
        setCaptionTitle(host.window()->windowTitle());
    }
    const auto themeChanged = [bar, caption = m_controls[Caption]] {
        const auto *theme = ThemeManager::instance();
        bar->setProperty("dividerColor", theme->semanticColor(QStringLiteral("border.subtle")));
        if (caption)
            caption->setProperty("ink", theme->semanticColor(QStringLiteral("text.primary")));
    };
    themeChanged();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, bar, themeChanged);
    host.installEventFilter(this);
    m_updating = false;
    setMenuShown(plan.mainMenu);
}

WindowTitleLayout::~WindowTitleLayout() {
    m_updating = true;
    m_host.removeEventFilter(this);
    for (const auto &widget : m_widgets)
        if (widget)
            widget->removeEventFilter(this);
    for (const auto &item : m_controls)
        if (item)
            item->setParentItem(nullptr);
}

void WindowTitleLayout::attachQuickPresentation(QQuickItem *parent) {
    if (m_quickParent == parent)
        return;
    for (const auto &connection : std::as_const(m_connections))
        disconnect(connection);
    m_connections.clear();
    m_quickParent = parent;
    m_root->setParentItem(parent);
    if (parent) {
        m_connections.append(connect(parent, &QQuickItem::widthChanged, this,
                                     &WindowTitleLayout::resizeQuickPresentation));
        m_connections.append(connect(parent, &QQuickItem::heightChanged, this,
                                     &WindowTitleLayout::resizeQuickPresentation));
        m_connections.append(connect(parent, &QQuickItem::windowChanged, this,
                                     &WindowTitleLayout::resizeQuickPresentation));
        resizeQuickPresentation();
    }
    sync();
}

QQuickItem *WindowTitleLayout::quickControl(Section section) const {
    return m_controls[section];
}

void WindowTitleLayout::resizeQuickPresentation() {
    if (!m_quickParent)
        return;
    rootObject()->setProperty("renderOffset", quickRenderWindowOffset(*rootObject()));
    rootObject()->setSize(m_quickParent->size());
    sync();
}

void WindowTitleLayout::setMenuShown(bool shown) {
    m_menuShown = shown;
    auto *menu = qobject_cast<MainMenuView *>(m_widgets[Menu].data());
    if (shown && menu) {
        if (menu->parentWidget() != &m_host) {
            menu->setParent(&m_host);
            menu->show();
        }
        if (!menu->quickStrip()) {
            installEditorQuickIcons(sharedEditorQmlEngine());
            QQuickItem *strip = nullptr;
            QMetaObject::invokeMethod(rootObject(), "createMenuStrip", Q_RETURN_ARG(QQuickItem *, strip));
            if (!strip)
                qFatal("The title bar could not create its menu strip");
            menu->bindQuickStrip(*strip);
        }
    }
    sync();
}

void WindowTitleLayout::setCaptionTitle(const QString &title) {
    if (auto *caption = quickControl(Caption))
        caption->setProperty("title", title);
}

void WindowTitleLayout::sync() {
    if (m_updating)
        return;
    const QScopedValueRollback guard(m_updating, true);
    auto *bar = rootObject();
    QVariantMap hints;
    bar->setProperty("mirrored", m_host.layoutDirection() == Qt::RightToLeft);
    if (auto *caption = quickControl(Caption))
        caption->setProperty("titleFont", m_host.font());
    for (size_t i = 0; i < m_widgets.size(); ++i) {
        auto *widget = m_widgets[i].data();
        if (!widget)
            continue;
        QWidgetItem item(widget);
        hints.insert(QString::fromLatin1(names[i]),
                     QVariantMap{
                         {"shown",         i != Menu || m_menuShown},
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
        if (!present)
            continue;
        auto *widget = m_widgets[i].data();
        const auto oldSize = widget->size();
        QWidgetItem item(widget);
        item.setGeometry(QRect(qRound(slot->x()), qRound(slot->y()), qRound(slot->width()),
                               qRound(slot->height())));
        if (i == Menu && m_quickParent && !widget->isVisible() && widget->size() != oldSize) {
            // The menu still uses QMenuBar's style metrics while its contents are in Quick.
            QResizeEvent resized(widget->size(), oldSize);
            QCoreApplication::sendEvent(widget, &resized);
        }
        if (auto *control = quickControl(Section(i)))
            control->setSize(slot->size());
    }
    if (changed)
        m_host.updateGeometry();
}

bool WindowTitleLayout::eventFilter(QObject *watched, QEvent *event) {
    if (!m_updating && rootObject()) {
        if (watched == &m_host && event->type() == QEvent::Resize) {
            if (!m_quickParent)
                m_root->setSize(m_host.size());
            sync();
        } else if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show ||
                   event->type() == QEvent::Hide || event->type() == QEvent::StyleChange ||
                   event->type() == QEvent::FontChange ||
                   event->type() == QEvent::LayoutDirectionChange) {
            sync();
        }
    }
    return QObject::eventFilter(watched, event);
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
