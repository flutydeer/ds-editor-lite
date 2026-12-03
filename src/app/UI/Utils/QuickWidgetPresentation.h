#pragma once

#include <QMetaObject>
#include <QMarginsF>
#include <QObject>
#include <QPointer>
#include <QVariantMap>

class QQuickItem;
class QQuickWidget;

// Keeps a widget-backed item alive when its visual parent moves into a shared scene.
class QuickWidgetPresentation final : public QObject {
public:
    QuickWidgetPresentation(QQuickWidget &widget, QQuickItem &item);
    QuickWidgetPresentation(QQuickWidget &widget, const QUrl &source, const QVariantMap &properties);
    void attach(QQuickItem *slot, QMarginsF insets = {});
    [[nodiscard]] QQuickItem *content() const;
    [[nodiscard]] QQuickItem *fallbackSlot() const;
    [[nodiscard]] bool isExternal() const;

private:
    void syncSize() const;

    QPointer<QQuickItem> m_item;
    QPointer<QQuickItem> m_fallback;
    QPointer<QQuickItem> m_slot;
    QMarginsF m_insets;
    QMetaObject::Connection m_widthConnection;
    QMetaObject::Connection m_heightConnection;
    QMetaObject::Connection m_destroyedConnection;
};
