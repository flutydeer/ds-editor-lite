#include "WindowTitleLayout.h"
#include "TitleBarSections.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QEvent>
#include <QQmlListReference>
#include <QQuickItem>
#include <QScopedValueRollback>
#include <QWidgetItem>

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
    addQuickWidgetBackground(*this, *bar,
                             [bar](QPointF origin) { bar->setProperty("windowOrigin", origin); });
    setGeometry(host.rect());
    lower();
    host.installEventFilter(this);
    sync();
}

WindowTitleLayout::~WindowTitleLayout() {
    m_updating = true;
    if (auto *host = parentWidget())
        host->removeEventFilter(this);
    for (const auto &widget : m_widgets)
        if (widget)
            widget->removeEventFilter(this);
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
        hints.insert(QString::fromLatin1(names[i]),
                     QVariantMap{
                         {"shown",         (i != Menu || m_menuShown) && !widget->isHidden()},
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
        if (!m_widgets[i] || !slot->property("present").toBool())
            continue;
        QWidgetItem item(m_widgets[i]);
        item.setGeometry(QRect(qRound(slot->x()), qRound(slot->y()), qRound(slot->width()),
                               qRound(slot->height())));
    }
    if (changed)
        parentWidget()->updateGeometry();
}

bool WindowTitleLayout::eventFilter(QObject *watched, QEvent *event) {
    if (!m_updating && rootObject()) {
        if (watched == parentWidget() && event->type() == QEvent::Resize) {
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
