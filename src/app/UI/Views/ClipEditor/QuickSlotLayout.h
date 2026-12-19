#pragma once

#include <QQuickItem>

inline void fillQuickSlot(QQuickItem &item, QQuickItem &slot) {
    item.setParentItem(&slot);
    const auto resize = [&item, &slot] { item.setSize(slot.size()); };
    QObject::connect(&slot, &QQuickItem::widthChanged, &item, resize);
    QObject::connect(&slot, &QQuickItem::heightChanged, &item, resize);
    resize();
}
