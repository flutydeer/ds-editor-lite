#include "QuickWidgetPresentation.h"

#include <QQuickItem>
#include <QQuickWidget>

QuickWidgetPresentation::QuickWidgetPresentation(QQuickWidget &widget, QQuickItem &item)
    : QObject(&widget), m_item(&item), m_fallback(new QQuickItem) {
    m_fallback->setParent(&widget);
    widget.setContent({}, nullptr, m_fallback);
    m_item->setParent(m_fallback);
    attach(nullptr);
}

void QuickWidgetPresentation::attach(QQuickItem *slot) {
    auto *destination = slot ? slot : m_fallback.data();
    if (!m_item || !destination)
        return;
    if (m_slot == destination)
        return;

    disconnect(m_widthConnection);
    disconnect(m_heightConnection);
    disconnect(m_destroyedConnection);
    m_slot = destination;
    m_item->setParentItem(destination);
    m_item->setPosition({});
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
        m_item->setSize(m_slot->size());
}
