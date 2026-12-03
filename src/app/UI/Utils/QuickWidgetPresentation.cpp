#include "QuickWidgetPresentation.h"

#include <QQuickItem>
#include <QQuickWidget>
#include <QQmlComponent>
#include <QQmlEngine>

namespace {
    QQuickItem *loadItem(QQuickWidget &widget, const QUrl &source, const QVariantMap &properties) {
        QQmlComponent component(widget.engine(), source);
        auto *item = qobject_cast<QQuickItem *>(component.createWithInitialProperties(properties));
        if (!item)
            qFatal("Cannot load %s: %s", qPrintable(source.toString()),
                   qPrintable(component.errorString()));
        return item;
    }
}

QuickWidgetPresentation::QuickWidgetPresentation(QQuickWidget &widget, QQuickItem &item)
    : QObject(&widget), m_item(&item), m_fallback(new QQuickItem) {
    m_fallback->setParent(&widget);
    widget.setContent({}, nullptr, m_fallback);
    m_item->setParent(m_fallback);
    const auto sizeHint = [this] {
        m_fallback->setImplicitWidth(m_item->implicitWidth());
        m_fallback->setImplicitHeight(m_item->implicitHeight());
    };
    connect(&item, &QQuickItem::implicitWidthChanged, this, sizeHint);
    connect(&item, &QQuickItem::implicitHeightChanged, this, sizeHint);
    sizeHint();
    attach(nullptr);
}

QuickWidgetPresentation::QuickWidgetPresentation(QQuickWidget &widget, const QUrl &source,
                                               const QVariantMap &properties)
    : QuickWidgetPresentation(widget, *loadItem(widget, source, properties)) {}

QQuickItem *QuickWidgetPresentation::content() const {
    return m_item;
}

void QuickWidgetPresentation::attach(QQuickItem *slot, QMarginsF insets) {
    auto *destination = slot ? slot : m_fallback.data();
    if (!m_item || !destination)
        return;
    if (m_slot == destination && m_insets == insets)
        return;

    disconnect(m_widthConnection);
    disconnect(m_heightConnection);
    disconnect(m_destroyedConnection);
    m_slot = destination;
    m_insets = insets;
    m_item->setParentItem(destination);
    m_item->setPosition({insets.left(), insets.top()});
    m_widthConnection = connect(destination, &QQuickItem::widthChanged, this,
                                &QuickWidgetPresentation::syncSize);
    m_heightConnection = connect(destination, &QQuickItem::heightChanged, this,
                                 &QuickWidgetPresentation::syncSize);
    if (slot) {
        m_destroyedConnection =
            connect(slot, &QObject::destroyed, this, [this] { attach(nullptr); });
    }
    syncSize();
}

QQuickItem *QuickWidgetPresentation::fallbackSlot() const {
    return m_fallback;
}

bool QuickWidgetPresentation::isExternal() const {
    return m_slot && m_slot != m_fallback;
}

void QuickWidgetPresentation::syncSize() const {
    if (m_slot && m_item)
        m_item->setSize({qMax(0.0, m_slot->width() - m_insets.left() - m_insets.right()),
                         qMax(0.0, m_slot->height() - m_insets.top() - m_insets.bottom())});
}
