#pragma once

#include <QMetaObject>
#include <QObject>
#include <QPointer>

class QQuickItem;
class QQuickWidget;

// Keeps a widget-backed item alive when its visual parent moves into a shared scene.
class QuickWidgetPresentation final : public QObject {
public:
    QuickWidgetPresentation(QQuickWidget &widget, QQuickItem &item);
    void attach(QQuickItem *slot);
    [[nodiscard]] QQuickItem *fallbackSlot() const;
    [[nodiscard]] bool isExternal() const;

private:
    void syncSize() const;

    QPointer<QQuickItem> m_item;
    QPointer<QQuickItem> m_fallback;
    QPointer<QQuickItem> m_slot;
    QMetaObject::Connection m_widthConnection;
    QMetaObject::Connection m_heightConnection;
    QMetaObject::Connection m_destroyedConnection;
};
