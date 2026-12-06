#pragma once

#include <QColor>
#include <QObject>
#include <QQuickItem>
#include <QQuickWindow>

class PopupWindowStyle final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE bool configureWindow(QQuickWindow *window, QQuickWindow *owner, QColor surface,
                                     QVariant initialPosition);
    Q_INVOKABLE QPointF below(QQuickItem *anchor, QSizeF size) const;
    Q_INVOKABLE QVariantMap choiceMetrics(const QFont &font, const QString &text) const;
    Q_INVOKABLE int menuRowHeight(const QFont &font) const;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
};
